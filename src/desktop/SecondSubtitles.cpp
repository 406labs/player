#include "SecondSubtitles.h"
#include "Playback.h"
#include "SpeechEnergy.h"
#include "SubtitleSource.h"
#include "SubtitleSync.h"
#include "TimingFix.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QSaveFile>
#include <QSettings>
#include <QTimer>
#include <QUuid>
#include <QtConcurrentRun>
#include <cmath>
#include <vector>

namespace {
bool identity(const SubtitleTiming &timing) {
    return timing.offset == 0 && timing.rate == 1 && timing.shifts.isEmpty();
}
}

SecondSubtitles::SecondSubtitles(Playback &player, SubtitleSync &sync) : player(player), sync(sync) {
    applyTimeout.setSingleShot(true);
    applyTimeout.setInterval(8000);
    connect(&applyTimeout, &QTimer::timeout, this, [this] { finishRender(false); });
    connect(&player, &Playback::mediaChanging, this, &SecondSubtitles::clear);
    connect(&player, &Playback::mediaReady, this, &SecondSubtitles::refresh);
    connect(&player, &Playback::tracksChanged, this, &SecondSubtitles::refresh);
    connect(&player, &Playback::changed, this, [this] {
        // A new audio offset moves where the speech is, like another audio track.
        if (!audio.isEmpty() && audio != audioIdentity()) refresh();
    });
    connect(&player, &Playback::subtitleSpeedChanged, this, &SecondSubtitles::speedChanged);
    connect(&sync, &SubtitleSync::optionsChanged, this, [this] {
        if (this->sync.suggestsFixes()) return suggest();
        if (listening) cancelDetection();
        if (fixState == FixOffered) clearFix();
    });
}

SecondSubtitles::~SecondSubtitles() {
    MediaExtraction::stop(extractor);
    SpeechEnergy::shared().cancel(listener);
}

QVariantMap SecondSubtitles::track() const {
    for (const auto &entry : player.subtitleTracks)
        if (entry.toMap().value("key").toString() == key) return entry.toMap();
    return {};
}

QString SecondSubtitles::audioIdentity() const {
    return player.audioKey + '\n' + QString::number(player.audioDelay, 'f', 3);
}

void SecondSubtitles::async(const QList<QByteArray> &arguments) {
    std::vector<const char *> args;
    for (const auto &argument : arguments) args.push_back(argument.constData());
    args.push_back(nullptr);
    mpv_command_async(player.handle(), Playback::quietReply, args.data());
}

void SecondSubtitles::clear() {
    MediaExtraction::stop(extractor);
    cancelDetection();
    ++renders;
    applyTimeout.stop();
    target.reset();
    whenApplied = {};
    selecting.clear();
    // Copies of a file still open go, and mpv drops them itself with a file that closes.
    for (const auto &path : player.secondCopies.keys()) dropCopy(path);
    pending.clear();
    shown.clear();
    cues.clear();
    source.clear();
    ass.clear();
    key.clear();
    current = {};
    before.reset();
    originalId = -1;
    requested = false;
    checked.clear();
    audio.clear();
    clearFix();
}

bool SecondSubtitles::needsCopy(const SubtitleTiming &value) const {
    return !identity(value) || player.subtitleSpeed != 1;
}

void SecondSubtitles::speedChanged() {
    if (key.isEmpty() || !player.loaded) return;
    // Every change replaces a copy still being made for the previous speed, and one on its way keeps its purpose.
    if (!cues.isEmpty()) render(target.value_or(current), std::exchange(whenApplied, {}));
    else if (!requested && needsCopy(current)) decode();
}

void SecondSubtitles::refresh() {
    if (!player.loaded) return;
    if (key != player.secondSubtitleKey) {
        clear();
        key = player.secondSubtitleKey;
        if (key.isEmpty()) return;
        current = player.record.subtitleTiming(key);
        originalId = track().value("trackId", -1).toInt();
    }
    if (key.isEmpty()) return;
    adoptCopy();
    // A check or an offer made for other audio no longer fits.
    if (!audio.isEmpty() && audio != audioIdentity()) {
        if (listening) cancelDetection();
        if (fixState == FixOffered) clearFix();
        audio.clear();
    }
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
           identity(current) && fixState == FixNone && checked != key + '\n' + audioIdentity() &&
           !QSettings().value(dismissalKey(), false).toBool();
}

void SecondSubtitles::suggest() {
    if (listening || cues.size() < TimingFix::minimumLines || !wantsSuggestion()) return;
    const unsigned request = ++detection;
    // The main track may already be reading this audio, and then both get the same pass.
    listener = SpeechEnergy::shared().listen(player.mediaPath(), MediaExtraction::selectedTrack(player.audioTracks),
                                             player.startTime(), this, [this, request](bool ok, const QList<float> &decibels) {
        if (request != detection) return;
        listener = 0;
        if (ok) fit(decibels, request);
        else listening = false;
    });
    listening = listener != 0;
    if (listening) audio = audioIdentity();
}

void SecondSubtitles::cancelDetection() {
    ++detection;
    SpeechEnergy::shared().cancel(std::exchange(listener, 0));
    listening = false;
}

void SecondSubtitles::fit(const QList<float> &decibels, unsigned request) {
    QList<DriftDetect::Cue> lines;
    lines.reserve(cues.size());
    for (const auto &cue : std::as_const(cues)) lines.append({cue.start, cue.end, current.shift(cue.start)});
    // The fit works in the audio file's own time. The audio offset moves what is heard.
    const double delay = player.audioDelay;
    const auto heard = audio;
    auto *watcher = new QFutureWatcher<DriftDetect::Result>(this);
    connect(watcher, &QFutureWatcher<DriftDetect::Result>::finished, this, [this, watcher, request, delay, heard] {
        watcher->deleteLater();
        if (request != detection) return;
        listening = false;
        // Only a result for the audio playing now counts.
        if (heard != audioIdentity()) return;
        auto result = watcher->result();
        result.offset += delay;
        QString found;
        const auto next = TimingFix::propose(result, current, false, found);
        if (!next) checked = key + '\n' + heard;
        else if (wantsSuggestion()) {
            offeredFor = heard;
            offer(*next);
        }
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
    // A fix already on its way waits for mpv.
    if (fixState != FixOffered || !suggested || whenApplied) return;
    if (offeredFor != audioIdentity() || key.isEmpty() || player.secondSubtitleKey != key || !player.loaded) {
        clearFix();
        return;
    }
    const auto next = *suggested, previous = current;
    // Saved and announced only once mpv shows it. Otherwise the previous timing stays, unsaved.
    render(next, [this, next, previous](bool shows) {
        if (!shows) return clearFix();
        save(next);
        before = previous;
        suggested.reset();
        fixState = FixApplied;
        emit fixChanged();
        emit player.indicatorRequested("cc", tr("Top subtitles fixed"), -1);
        // Offer Undo for a moment, as for the main track.
        const unsigned request = ++applied;
        QTimer::singleShot(8000, this, [this, request] {
            if (request == applied && fixState == FixApplied) clearFix();
        });
    });
}

void SecondSubtitles::undoFix() {
    if (fixState != FixApplied) return;
    QSettings().setValue(dismissalKey(), true);
    clearFix();
    const auto previous = before.value_or(SubtitleTiming{});
    before.reset();
    if (!key.isEmpty() && player.secondSubtitleKey == key && player.loaded)
        render(previous, [this, previous](bool shows) { if (shows) save(previous); });
}

void SecondSubtitles::dismissFix() {
    if (fixState != FixOffered) return;
    QSettings().setValue(dismissalKey(), true);
    clearFix();
}

void SecondSubtitles::save(const SubtitleTiming &value) {
    current = value;
    player.record.setSubtitleTiming(key, current);
    player.save();
}

void SecondSubtitles::dropCopy(const QString &path) {
    if (const int id = player.secondCopies.value(path, -1); id > 0) async({"sub-remove", QByteArray::number(id)});
    player.secondCopies.remove(path);
    QFile::remove(path);
}

void SecondSubtitles::select(int id) {
    const auto value = QByteArray::number(id);
    const char *data = value.constData();
    mpv_set_property_async(player.handle(), Playback::quietReply, "secondary-sid", MPV_FORMAT_STRING, &data);
}

void SecondSubtitles::showOriginal() {
    if (!selecting.isEmpty()) dropCopy(std::exchange(selecting, {}));
    if (shown.isEmpty()) return;
    if (originalId > 0) select(originalId);
    dropCopy(std::exchange(shown, {}));
}

void SecondSubtitles::finishRender(bool shows) {
    applyTimeout.stop();
    target.reset();
    if (!shows) {
        // Back to what showed before: the previous copy or the track itself.
        if (!pending.isEmpty()) dropCopy(std::exchange(pending, {}));
        if (!selecting.isEmpty()) {
            dropCopy(std::exchange(selecting, {}));
            const int previous = shown.isEmpty() ? originalId : player.secondCopies.value(shown, -1);
            if (previous > 0) select(previous);
        }
    }
    if (const auto done = std::exchange(whenApplied, {})) done(shows);
}

// Shows a copy once mpv lists it, confirms it once mpv shows it, and removes copies no longer wanted.
void SecondSubtitles::adoptCopy() {
    if (!pending.isEmpty()) {
        if (const int id = player.secondCopies.value(pending, -1); id > 0) {
            select(id);
            selecting = std::exchange(pending, {});
        }
    }
    if (!selecting.isEmpty() && player.secondCopyShown == selecting) {
        const auto previous = std::exchange(shown, std::exchange(selecting, {}));
        if (!previous.isEmpty()) dropCopy(previous);
        finishRender(true);
    }
    for (auto it = player.secondCopies.cbegin(); it != player.secondCopies.cend(); ++it) {
        if (it.value() > 0 && it.key() != pending && it.key() != selecting && it.key() != shown) {
            const auto stale = it.key();
            dropCopy(stale);
            return adoptCopy();
        }
    }
}

void SecondSubtitles::render(const SubtitleTiming &value, Applied done) {
    const unsigned request = ++renders;
    // A newer request replaces one still under way, which then never shows.
    if (const auto superseded = std::exchange(whenApplied, std::move(done))) superseded(false);
    if (!pending.isEmpty()) dropCopy(std::exchange(pending, {}));
    if (!selecting.isEmpty()) dropCopy(std::exchange(selecting, {}));
    target = value;
    if (!needsCopy(value)) {
        showOriginal();
        return finishRender(true);
    }
    if (source.isEmpty() || !directory.isValid()) return finishRender(false);
    // mpv multiplies subtitle times by the main track's speed, so the copy's times are divided by it.
    auto played = value;
    if (const double speed = player.subtitleSpeed; speed > 0 && speed != 1) {
        played.rate /= speed;
        played.offset /= speed;
        for (auto &shift : played.shifts) shift /= speed;
    }
    const bool styled = !ass.isEmpty();
    // Playback finds the copy in mpv's list by this clean form of its path.
    const auto name = QDir::cleanPath(directory.filePath(QUuid::createUuid().toString(QUuid::Id128) + (styled ? ".ass" : ".srt")));
    // mpv answers within moments. A copy it never lists or shows counts as refused.
    applyTimeout.start();
    auto *watcher = new QFutureWatcher<bool>(this);
    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, request, name, forKey = key] {
        watcher->deleteLater();
        if (request != renders || forKey != key || !player.loaded) {
            QFile::remove(name);
            return;
        }
        if (!watcher->result()) return finishRender(false);
        pending = name;
        player.secondCopies.insert(name, -1);
        async({"sub-add", name.toUtf8(), "auto"});
    });
    watcher->setFuture(QtConcurrent::run([source = source, ass = ass, played, styled, name] {
        const auto data = styled ? SubtitleTiming::styledSource(ass, &played) : played.retimeSrt(source, 0, 360000000);
        // Close the file handle before mpv reopens it, including on Windows.
        QSaveFile file(name);
        return !data.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
    }));
}
