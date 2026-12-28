#include "SecondSubtitles.h"
#include "Playback.h"
#include "SpeechEnergy.h"
#include "SubtitleSource.h"
#include "SubtitleSync.h"
#include "TimingFix.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFutureWatcher>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSettings>
#include <QTimer>
#include <QUuid>
#include <QtConcurrentRun>
#include <cmath>

namespace {
bool identity(const SubtitleTiming &timing) {
    return timing.offset == 0 && timing.rate == 1 && timing.shifts.isEmpty();
}
}

SecondSubtitles::SecondSubtitles(Playback &player, SubtitleSync &sync) : player(player), sync(sync) {
    connect(&player, &Playback::mediaChanging, this, &SecondSubtitles::clear);
    connect(&player, &Playback::mediaReady, this, &SecondSubtitles::refresh);
    connect(&player, &Playback::tracksChanged, this, &SecondSubtitles::refresh);
    connect(&player, &Playback::subtitleSpeedChanged, this, &SecondSubtitles::speedChanged);
    connect(&sync, &SubtitleSync::optionsChanged, this, [this] {
        if (this->sync.suggestsFixes()) return suggest();
        if (listening) cancelDetection();
        if (fixState == FixOffered) clearFix();
    });
}

SecondSubtitles::~SecondSubtitles() {
    MediaExtraction::stop(extractor);
    MediaExtraction::stop(listener);
}

QVariantMap SecondSubtitles::track() const {
    for (const auto &entry : player.subtitleTracks)
        if (entry.toMap().value("key").toString() == key) return entry.toMap();
    return {};
}

void SecondSubtitles::clear() {
    MediaExtraction::stop(extractor);
    cancelDetection();
    removeRendered(false);
    cues.clear();
    source.clear();
    ass.clear();
    key.clear();
    current = {};
    before.reset();
    originalId = -1;
    requested = false;
    checked.clear();
    clearFix();
}

double SecondSubtitles::mainSpeed() const {
    double speed = 1;
    mpv_get_property(player.handle(), "sub-speed", MPV_FORMAT_DOUBLE, &speed);
    return speed > 0 && std::isfinite(speed) ? speed : 1;
}

bool SecondSubtitles::needsCopy(const SubtitleTiming &value) const {
    return !identity(value) || mainSpeed() != 1;
}

void SecondSubtitles::speedChanged() {
    if (key.isEmpty() || committing || !player.loaded) return;
    if (!cues.isEmpty()) {
        if (needsCopy(current) || player.secondRenderedId >= 0) render(current);
    } else if (!requested && needsCopy(current)) decode();
}

void SecondSubtitles::refresh() {
    if (!player.loaded || committing) return;
    if (key != player.secondSubtitleKey) {
        clear();
        key = player.secondSubtitleKey;
        if (key.isEmpty()) return;
        current = player.record.subtitleTiming(key);
        originalId = track().value("trackId", -1).toInt();
    }
    if (key.isEmpty()) return;
    // Saved corrections need a retimed copy, and a quiet check for a fix needs the lines.
    if (!requested && (needsCopy(current) || wantsSuggestion())) decode();
    else suggest();
}

void SecondSubtitles::decode() {
    const auto chosen = track();
    auto args = MediaExtraction::input(player.mediaPath(), chosen, false);
    requested = true;
    // Image subtitles have no lines to read or retime.
    if (args.isEmpty()) return;
    SubtitleSource::extract(this, extractor, args, chosen, [this](const QByteArray &data, const QByteArray &styled) {
        ass = styled;
        source = data;
        cues = SubtitleTiming::parseSrt(source);
        if (!cues.isEmpty() && needsCopy(current)) render(current);
        suggest();
    });
}

QString SecondSubtitles::dismissalKey() const {
    return "subtitles/fixDismissed/" + QCryptographicHash::hash((player.mediaPath() + '\n' + key).toUtf8(),
                                                                 QCryptographicHash::Sha256).toHex();
}

bool SecondSubtitles::wantsSuggestion() const {
    return sync.suggestsFixes() && !key.isEmpty() && player.loaded && player.hasVideo &&
           player.duration >= TimingFix::minimumDuration && !track().contains("translationId") &&
           identity(current) && fixState == FixNone && checked != key + '\n' + player.audioKey &&
           !QSettings().value(dismissalKey(), false).toBool();
}

void SecondSubtitles::suggest() {
    if (listening || cues.size() < TimingFix::minimumLines || !wantsSuggestion()) return;
    const auto audio = MediaExtraction::selectedTrack(player.audioTracks);
    if (MediaExtraction::input(player.mediaPath(), audio, true).isEmpty()) return;
    const unsigned request = ++detection;
    listening = true;
    // A process that fails to start can report it before listen() returns.
    if (!SpeechEnergy::listen(this, listener, player.mediaPath(), audio, player.startTime(),
                              [this, request](bool ok, const QList<float> &decibels) {
        if (request != detection) return;
        if (ok) fit(decibels, request);
        else listening = false;
    })) listening = false;
}

void SecondSubtitles::cancelDetection() {
    ++detection;
    MediaExtraction::stop(listener);
    listening = false;
}

void SecondSubtitles::fit(const QList<float> &decibels, unsigned request) {
    QList<DriftDetect::Cue> lines;
    lines.reserve(cues.size());
    for (const auto &cue : std::as_const(cues)) lines.append({cue.start, cue.end, current.shift(cue.start)});
    // The fit works in the audio file's own time. The audio offset moves what is heard.
    const double delay = player.audioDelay;
    auto *watcher = new QFutureWatcher<DriftDetect::Result>(this);
    connect(watcher, &QFutureWatcher<DriftDetect::Result>::finished, this, [this, watcher, request, delay] {
        watcher->deleteLater();
        if (request != detection) return;
        listening = false;
        auto result = watcher->result();
        result.offset += delay;
        QString found;
        const auto next = TimingFix::propose(result, current, false, found);
        if (!next) checked = key + '\n' + player.audioKey;
        else if (wantsSuggestion()) offer(*next);
    });
    watcher->setFuture(QtConcurrent::run([decibels, lines] {
        return DriftDetect::detect(DriftDetect::speech(decibels), lines);
    }));
}

void SecondSubtitles::offer(const SubtitleTiming &next) {
    suggested = next;
    summary = TimingFix::describe(next);
    fixState = FixOffered;
    emit fixChanged();
    if (sync.autoFixes()) applyFix();
}

void SecondSubtitles::clearFix() {
    if (fixState == FixNone && !suggested) return;
    fixState = FixNone;
    suggested.reset();
    emit fixChanged();
}

void SecondSubtitles::applyFix() {
    if (fixState != FixOffered || !suggested) return;
    const auto previous = current;
    if (!commit(*suggested)) { clearFix(); return; }
    before = previous;
    suggested.reset();
    fixState = FixApplied;
    emit fixChanged();
    emit player.indicatorRequested("cc", tr("Top subtitles fixed"), -1);
    // Offer Undo for a moment, as for the main track.
    const unsigned request = detection;
    QTimer::singleShot(8000, this, [this, request] {
        if (request == detection && fixState == FixApplied) clearFix();
    });
}

void SecondSubtitles::undoFix() {
    if (fixState != FixApplied) return;
    QSettings().setValue(dismissalKey(), true);
    clearFix();
    commit(before.value_or(SubtitleTiming{}));
    before.reset();
}

void SecondSubtitles::dismissFix() {
    if (fixState != FixOffered) return;
    QSettings().setValue(dismissalKey(), true);
    clearFix();
}

bool SecondSubtitles::commit(const SubtitleTiming &value) {
    if (key.isEmpty() || player.secondSubtitleKey != key || !player.loaded || !std::isfinite(value.offset)) return false;
    if (!render(value)) return false;
    current = value;
    player.record.setSubtitleTiming(key, current);
    player.save();
    return true;
}

void SecondSubtitles::removeRendered(bool restore) {
    if (player.secondRenderedId < 0) return;
    if (restore && originalId > 0)
        mpv_set_property_string(player.handle(), "secondary-sid", QByteArray::number(originalId).constData());
    player.command({"sub-remove", QString::number(player.secondRenderedId)});
    player.secondRenderedId = -1;
    if (!renderedPath.isEmpty()) QFile::remove(renderedPath);
    renderedPath.clear();
}

// mpv has no speed setting for the secondary track, so any correction plays from a retimed copy.
bool SecondSubtitles::render(const SubtitleTiming &value) {
    committing = true;
    const auto done = qScopeGuard([this] { committing = false; player.refreshTracks(); });
    if (!needsCopy(value)) {
        removeRendered(true);
        return true;
    }
    // mpv multiplies subtitle times by the main track's speed, so the copy's times are divided by it.
    auto played = value;
    if (const double speed = mainSpeed(); speed != 1) {
        played.rate /= speed;
        played.offset /= speed;
        for (auto &shift : played.shifts) shift /= speed;
    }
    const bool styled = !ass.isEmpty();
    const auto data = styled ? SubtitleTiming::styledSource(ass, &played) : played.retimeSrt(source, 0, 360000000);
    if (data.isEmpty() || !directory.isValid()) return false;
    // Close the file handle before mpv reopens it, including on Windows.
    const auto name = directory.filePath(QUuid::createUuid().toString(QUuid::Id128) + (styled ? ".ass" : ".srt"));
    QSaveFile file(name);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) return false;
    const auto path = name.toUtf8();
    const char *command[] = {"sub-add", path.constData(), "auto", nullptr};
    int64_t count = 0, id = -1;
    // The new track is the last one.
    if (mpv_command(player.handle(), command) < 0 ||
        mpv_get_property(player.handle(), "track-list/count", MPV_FORMAT_INT64, &count) < 0 || count < 1 ||
        mpv_get_property(player.handle(), ("track-list/" + QByteArray::number(count - 1) + "/id").constData(), MPV_FORMAT_INT64, &id) < 0) {
        QFile::remove(name);
        return false;
    }
    const int previous = player.secondRenderedId;
    const auto previousPath = renderedPath;
    player.secondRenderedId = int(id);
    renderedPath = name;
    if (mpv_set_property_string(player.handle(), "secondary-sid", QByteArray::number(id).constData()) < 0) {
        player.command({"sub-remove", QString::number(id)});
        QFile::remove(name);
        player.secondRenderedId = previous;
        renderedPath = previousPath;
        return false;
    }
    if (previous > 0) {
        player.command({"sub-remove", QString::number(previous)});
        QFile::remove(previousPath);
    }
    return true;
}
