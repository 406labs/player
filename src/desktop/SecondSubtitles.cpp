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

// The lines as subtitles whose every line starts with {\an8}. mpv shows them in its own subtitle style, the main
// line's, with the margin it keeps below the main line kept above them instead, measured on the whole view as for the
// main line, so the first row stays put whatever the number of rows. mpv 0.41 and 0.42 have no option to anchor the
// second subtitle by its top edge: secondary-sub-pos never moves a top-aligned line, and sub-align-y moves the main line
// too. The tag takes effect because secondary-sub-ass-override is "no" while a copy shows.
QByteArray topCopy(QList<SubtitleCue> cues, const SubtitleTiming &timing) {
    for (auto &cue : cues) cue.text.prepend(QStringLiteral("{\\an8}"));
    return timing.renderSrt(cues, 0, 360000000);
}
}

SecondSubtitles::SecondSubtitles(Playback &player, SubtitleSync &sync) : player(player), sync(sync) {
    applyTimeout.setSingleShot(true);
    applyTimeout.setInterval(8000);
    connect(&applyTimeout, &QTimer::timeout, this, [this] { cancelJob(true); });
    connect(&player, &Playback::mediaChanging, this, &SecondSubtitles::clear);
    connect(&player, &Playback::mediaChanging, &SpeechEnergy::shared(), &SpeechEnergy::forget);
    connect(&player, &Playback::mediaReady, this, &SecondSubtitles::refresh);
    connect(&player, &Playback::tracksChanged, this, &SecondSubtitles::refresh);
    connect(&player, &Playback::changed, this, [this] {
        // A new audio offset moves where the speech is, like another audio track.
        const auto now = audioIdentity();
        if ((!audio.isEmpty() && audio != now) || (job && !job->audio.isEmpty() && job->audio != now)) refresh();
    });
    connect(&player, &Playback::subtitleSpeedChanged, this, &SecondSubtitles::restart);
    // What the viewer turns off or replaces is forgotten at once. Waiting for mpv's answers to earlier requests would
    // keep the old track, which a change of speed would then bring back.
    connect(&player, &Playback::secondChosen, this, [this] {
        if (key == this->player.secondSubtitleKey) return;
        clear();
        refresh();
    });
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

bool SecondSubtitles::async(const QList<QByteArray> &arguments) {
    std::vector<const char *> args;
    for (const auto &argument : arguments) args.push_back(argument.constData());
    args.push_back(nullptr);
    return player.sendSecond([&](uint64_t reply) { return mpv_command_async(player.handle(), reply, args.data()); });
}

void SecondSubtitles::clear() {
    MediaExtraction::stop(extractor);
    cancelDetection();
    // Nothing is selected again: the viewer's own choice, or another file, is what shows. Copies left over go once mpv
    // lists them.
    cancelJob(false);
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

void SecondSubtitles::restart() {
    if (key.isEmpty() || !player.loaded) return;
    // Every change replaces a copy still being made for the previous one. A fix or Undo on its way keeps its purpose.
    if (!cues.isEmpty()) {
        if (job) {
            const auto timing = job->timing;
            const auto forAudio = job->audio;
            start(timing, std::exchange(job->done, {}), forAudio);
        } else start(current);
    }
    else if (!requested) decode();
}


void SecondSubtitles::refresh() {
    if (!player.loaded) return;
    // A fix, check or offer for other audio no longer fits. None of this asks mpv for anything.
    if (job && !job->audio.isEmpty() && job->audio != audioIdentity()) cancelJob(true);
    if (!audio.isEmpty() && audio != audioIdentity()) {
        if (listening) cancelDetection();
        if (fixState == FixOffered) clearFix();
        audio.clear();
    }
    // Everything below reads the track list, which is only complete once mpv has answered every request of ours.
    // Playback reads it again then.
    if (player.secondRequests) return;
    if (key != player.secondSubtitleKey) {
        clear();
        key = player.secondSubtitleKey;
        if (!key.isEmpty()) {
            current = player.record.subtitleTiming(key);
            originalId = track().value("trackId", -1).toInt();
        }
    }
    if (key.isEmpty()) return collect();
    advance();
    // Saved corrections need a retimed copy, and a quiet check for a fix needs the lines.
    // The lines make the copy that places the top line, and a quiet check for a fix needs them too.
    if (!requested) decode();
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
        if (!cues.isEmpty()) start(current);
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

void SecondSubtitles::hideUndoLater() {
    // Offer Undo for a moment, as for the main track.
    const unsigned request = ++applied;
    QTimer::singleShot(8000, this, [this, request] {
        if (request == applied && fixState == FixApplied) clearFix();
    });
}

void SecondSubtitles::applyFix() {
    // A fix or Undo already on its way waits for mpv.
    if (fixState != FixOffered || !suggested || (job && job->done)) return;
    if (offeredFor != audioIdentity() || key.isEmpty() || player.secondSubtitleKey != key || !player.loaded) {
        clearFix();
        return;
    }
    const auto next = *suggested, previous = current;
    // Saved and announced only once mpv shows it, for the audio it was found for. Otherwise nothing changes.
    start(next, [this, next, previous](bool shows) {
        if (!shows) return clearFix();
        save(next);
        before = previous;
        suggested.reset();
        fixState = FixApplied;
        emit fixChanged();
        emit player.indicatorRequested("cc", tr("Top subtitles fixed"), -1);
        hideUndoLater();
    }, offeredFor);
}

void SecondSubtitles::undoFix() {
    if (fixState != FixApplied || (job && job->done)) return;
    if (key.isEmpty() || player.secondSubtitleKey != key || !player.loaded) return;
    const auto previous = before.value_or(SubtitleTiming{});
    // Undo stays offered while it waits, and for a while again if mpv doesn't show the previous timing.
    ++applied;
    start(previous, [this, previous](bool shows) {
        if (!shows) return hideUndoLater();
        QSettings().setValue(dismissalKey(), true);
        save(previous);
        before.reset();
        clearFix();
    });
}

void SecondSubtitles::dismissFix() {
    if (fixState != FixOffered) return;
    QSettings().setValue(dismissalKey(), true);
    if (job && job->done) cancelJob(true);
    clearFix();
}

void SecondSubtitles::save(const SubtitleTiming &value) {
    current = value;
    player.record.setSubtitleTiming(key, current);
    player.save();
}

// A copy places itself, so mpv uses its own style. The track as it is relies on mpv's placement at the top. Going to a
// copy, the track changes first, and going back the style does, so neither shows for a moment in the other's style.
bool SecondSubtitles::select(int id, bool copy) {
    const auto value = QByteArray::number(id);
    const char *data = value.constData();
    const char *mode = copy ? "no" : "strip";
    const auto track = [&] {
        return player.sendSecond([&](uint64_t reply) {
            return mpv_set_property_async(player.handle(), reply, "secondary-sid", MPV_FORMAT_STRING, &data);
        });
    };
    const auto style = [&] {
        return player.sendSecond([&](uint64_t reply) {
            return mpv_set_property_async(player.handle(), reply, "secondary-sub-ass-override", MPV_FORMAT_STRING, &mode);
        });
    };
    return copy ? track() && style() : style() && track();
}

bool SecondSubtitles::showing(const QString &copy) const {
    if (copy.isEmpty()) return player.secondCopyShown.isEmpty() && player.secondSubtitleId() == originalId;
    return player.secondCopyShown == copy;
}

// Ends the job without touching what mpv shows. Whoever waits learns that it didn't apply, and its token goes with
// it, so a late worker only deletes its file. What shows is then put right from the track list, by advance().
void SecondSubtitles::cancelJob(bool tell) {
    applyTimeout.stop();
    if (!job) return;
    const auto done = std::move(job->done);
    job.reset();
    if (tell && done) done(false);
}

// Everything follows mpv's track list: a copy is selected once it is listed, a job ends once mpv shows its timing,
// and with no job left, mpv is asked to show the timing last confirmed. A copy nothing uses is removed once listed.
void SecondSubtitles::advance() {
    if (player.secondRequests) return;
    if (job && job->stage == Job::Adding) {
        if (const int id = player.secondCopies.value(job->copy, -1); id > 0) {
            job->stage = Job::Selecting;
            if (!select(id, true)) cancelJob(true);
        }
    }
    if (job && job->stage == Job::Selecting && showing(job->copy)) {
        applyTimeout.stop();
        auto work = std::move(*job);
        job.reset();
        shown = work.copy;
        if (work.done) work.done(true);
    }
    // Whatever mpv shows that isn't the confirmed timing, such as a copy a cancelled job selected late, is put right,
    // unless a job is waiting for mpv to show its own copy.
    if ((!job || job->stage != Job::Selecting) && !showing(shown)) {
        const int wanted = shown.isEmpty() ? originalId : player.secondCopies.value(shown, -1);
        if (wanted > 0) select(wanted, !shown.isEmpty());
    }
    collect();
}

void SecondSubtitles::collect() {
    if (player.secondRequests) return;
    // The copy mpv shows stays until mpv shows something else: removing it would leave no second subtitle at all.
    for (auto it = player.secondCopies.cbegin(); it != player.secondCopies.cend(); ++it)
        if (it.value() > 0 && it.key() != shown && it.key() != player.secondCopyShown && (!job || it.key() != job->copy))
            async({"sub-remove", QByteArray::number(it.value())});
}

void SecondSubtitles::start(const SubtitleTiming &value, Applied done, const QString &forAudio) {
    // A newer request replaces one still under way, which then never applies.
    cancelJob(true);
    const unsigned token = ++generation;
    job = Job{token, value, std::move(done), forAudio};
    // mpv answers within moments. A request it never carries out counts as refused.
    applyTimeout.start();
    if (!needsCopy()) {
        // Without lines only the track's own timing can show. Asked for even when the list says it shows, as that list
        // may predate a request still on its way. The job ends once a list read after mpv's answer shows it.
        job->stage = Job::Selecting;
        if (!identity(value) || originalId <= 0 || !select(originalId, false)) cancelJob(true);
        return;
    }
    if (!directory.isValid()) return cancelJob(true);
    // mpv multiplies subtitle times by the main track's speed, so the copy's times are divided by it.
    auto played = value;
    if (const double speed = player.subtitleSpeed; speed > 0 && speed != 1) {
        played.rate /= speed;
        played.offset /= speed;
        for (auto &shift : played.shifts) shift /= speed;
    }
    // Playback finds the copy in mpv's list by this clean form of its path.
    const auto name = QDir::cleanPath(directory.filePath(QUuid::createUuid().toString(QUuid::Id128) + ".srt"));
    auto *watcher = new QFutureWatcher<bool>(this);
    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, token, name] {
        watcher->deleteLater();
        if (!job || job->id != token) {
            QFile::remove(name);
            return;
        }
        if (!watcher->result()) {
            QFile::remove(name);
            return cancelJob(true);
        }
        // A request mpv refuses at once gets no answer, so the job ends here.
        if (!async({"sub-add", name.toUtf8(), "auto"})) {
            QFile::remove(name);
            return cancelJob(true);
        }
        job->copy = name;
        job->stage = Job::Adding;
        player.secondCopies.insert(name, -1);
    });
    watcher->setFuture(QtConcurrent::run([cues = cues, played, name] {
        const auto data = topCopy(cues, played);
        // Close the file handle before mpv reopens it, including on Windows.
        QSaveFile file(name);
        return !data.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
    }));
}
