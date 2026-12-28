#include "ClipExport.h"
#include "Playback.h"
#include <QDesktopServices>
#include <QFileDialog>
#include <QRegularExpression>
#include <cmath>

namespace {
QVariantMap selectedAudio(const Playback &player) {
    for (const auto &track : player.audioTracks)
        if (track.toMap().value("selected").toBool()) return track.toMap();
    return {};
}
}

ClipExport::ClipExport(Playback &player) : player(player) {
    connect(&player, &Playback::changed, this, &ClipExport::availabilityChanged);
    connect(&player, &Playback::tracksChanged, this, &ClipExport::availabilityChanged);
    connect(&player.navigation, &Navigation::bookmarksChanged, this, &ClipExport::availabilityChanged);
    connect(&player, &Playback::subtitleLineChanged, this, &ClipExport::remember);
    connect(&player, &Playback::mediaChanging, this, [this] {
        if (editing) toggle();
        markedStart = markedEnd = -1;
        seen.clear();
    });
    previewTimer.setInterval(30);
    connect(&previewTimer, &QTimer::timeout, this, &ClipExport::updatePreview);
    connect(&process, &MediaProcess::readyReadStandardOutput, this, [this] {
        if (phase != Export) return;
        while (process.canReadLine()) {
            const auto line = process.readLine();
            watch.progress(line);
            if (!line.startsWith("out_time_us=")) continue;
            const bool last = runs.isEmpty();
            const double span = last ? qMax(end() - start(), job.scanEnd) : end() - start();
            const double part = qBound(0., line.mid(12).toDouble() / 1000000 / span, 1.);
            const double next = finished + ((last ? .99 : soundShare) - finished) * part;
            if (next <= progress) continue;
            progress = next;
            emit progressChanged();
        }
    });
    connect(&process, &MediaProcess::readyReadStandardError, this, [this] {
        log = (log + process.readAllStandardError()).right(2000);
    });
    connect(&process, &MediaProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
#ifdef Q_OS_LINUX
        log = tr("FFmpeg could not start. Install FFmpeg with your package manager and try again.").toUtf8();
#else
        log = tr("FFmpeg could not start. Check that it is installed.").toUtf8();
#endif
        finish(false);
    });
    connect(&process, &MediaProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        const bool success = code == 0 && status == QProcess::NormalExit;
        if (!cancelling && !stuck && (phase != Export || (success && !runs.isEmpty()))) return next(success);
        finish(success);
    });
    checkLimit.setSingleShot(true);
    checkLimit.setInterval(5000);
    connect(&checkLimit, &QTimer::timeout, &process, &MediaProcess::kill);
    connect(&watch, &ClipWatch::stuck, this, [this] {
        stuck = true;
        process.kill();
    });
}

ClipExport::~ClipExport() {
    if (running()) {
        cancel();
        process.waitForFinished();
    }
}

bool ClipExport::canExport() const {
    return player.loaded && player.duration > 0 && std::isfinite(player.duration) &&
           (player.hasVideo || !selectedAudio(player).isEmpty());
}

ClipRange ClipExport::surrounding() const {
    ClipRange boundaries{player.duration, -1, -1};
    const auto marks = player.navigation.bookmarks();
    for (const auto &mark : marks) {
        const double time = mark.toMap().value("time").toDouble();
        if (time <= player.position) boundaries.start = time;
        else { boundaries.end = time; break; }
    }
    return boundaries;
}

bool ClipExport::canUseBookmarks() const {
    return !running() && canExport() && surrounding().valid();
}

QString ClipExport::title(ClipFormat::Mode mode) {
    switch (mode) {
    case ClipFormat::Joined: return tr("Video + audio · one file");
    case ClipFormat::Video: return tr("Video only");
    case ClipFormat::Audio: return tr("Audio only");
    case ClipFormat::Separate: return tr("Video and audio · separate files");
    }
    return {};
}

QVariantList ClipExport::formats() const {
    if (!canExport()) return {};
    ClipFormat tracks;
    tracks.videoStream = player.hasVideo ? 0 : -1;
    tracks.audioStream = selectedAudio(player).isEmpty() ? -1 : 0;
    QVariantList list;
    for (auto mode : tracks.modes()) list << QVariantMap{{"mode", int(mode)}, {"title", title(mode)}};
    return list;
}

void ClipExport::remember() {
    // Playback asks again once the seek lands.
    if (player.seekState != Playback::SeekState::Landed) return;
    auto *mpv = player.handle();
    int64_t track = -1;
    double first = 0, last = 0;
    if (mpv_get_property(mpv, "sid", MPV_FORMAT_INT64, &track) < 0 ||
        mpv_get_property(mpv, "sub-start", MPV_FORMAT_DOUBLE, &first) < 0 ||
        mpv_get_property(mpv, "sub-end", MPV_FORMAT_DOUBLE, &last) < 0 || !(last > first)) return;
    for (const auto &line : std::as_const(seen))
        if (line.track == track && line.first == first) return;
    seen.append({track, first, last});
    if (seen.size() > 2000) seen.removeFirst();
}

ClipRange ClipExport::line() const {
    auto *mpv = player.handle();
    int64_t track = -1;
    double first = 0, last = 0, speed = 1, delay = 0;
    if (mpv_get_property(mpv, "sid", MPV_FORMAT_INT64, &track) < 0) return {};
    // mpv reports a line's own times. The screen shows them after the track's timing corrections,
    // and a track with scoped shifts plays from a retimed copy with its own id.
    mpv_get_property(mpv, "sub-speed", MPV_FORMAT_DOUBLE, &speed);
    mpv_get_property(mpv, "sub-delay", MPV_FORMAT_DOUBLE, &delay);
    const auto range = [&](double from, double to) {
        return ClipRange{player.duration, qMax(0., from * speed + delay), qMin(player.duration, to * speed + delay)};
    };
    if (mpv_get_property(mpv, "sub-start", MPV_FORMAT_DOUBLE, &first) >= 0 &&
        mpv_get_property(mpv, "sub-end", MPV_FORMAT_DOUBLE, &last) >= 0 && range(first, last).valid())
        return range(first, last);
    // Between lines, the one just heard. Before any, the next one.
    ClipRange previous, next;
    for (const auto &line : seen) {
        const auto candidate = range(line.first, line.last);
        if (line.track != track || !candidate.valid()) continue;
        if (candidate.end <= player.position) {
            if (player.position - candidate.end <= 60 && (!previous.valid() || candidate.end > previous.end)) previous = candidate;
        } else if (candidate.start - player.position <= 60 && (!next.valid() || candidate.start < next.start)) next = candidate;
    }
    return previous.valid() ? previous : next;
}

ClipRange ClipExport::last(double seconds) const {
    const double to = qMin(player.duration, player.position);
    return {player.duration, qMax(0., to - seconds), to};
}

void ClipExport::quickExport(const QString &range, int mode, const QString &folder) {
    if (!canExport()) return;
    if (running()) {
        emit player.indicatorRequested("scissors", tr("Wait for the current export to finish"), -1);
        return;
    }
    player.settledPosition();
    bool number = false;
    const double seconds = range.startsWith("last") ? range.mid(4).toDouble(&number) : 0;
    const auto bounds = range == "line" ? line() : range == "bookmarks" ? surrounding()
                      : number && seconds > 0 ? last(seconds) : ClipRange{};
    if (!bounds.valid()) {
        emit player.indicatorRequested(range == "line" ? "cc" : "scissors", range == "line" ? tr("No subtitle line near the playhead") :
                                       range == "bookmarks" ? tr("No bookmarks around the playhead") : tr("Nothing has played yet"), -1);
        return;
    }
    if (editing) toggle();
    prepare();
    job.range = bounds;
    // Name one-click clips by where they start, such as "Episode 1m04s", instead of "Episode clip".
    const auto at = qint64(bounds.start);
    const auto two = [](qint64 value) { return QString::number(value).rightJustified(2, '0'); };
    job.name = job.name.chopped(5) + ' ' + (at >= 3600 ? QString::number(at / 3600) + 'h' + two(at / 60 % 60) + 'm'
                                                       : QString::number(at / 60) + 'm') + two(at % 60) + 's';
    quick = true;
    const int index = int(job.modes().indexOf(ClipFormat::Mode(mode)));
    // Keep the media when the subtitle track on screen can't be saved as SRT.
    if (index < 0 || !QDir().mkpath(folder) ||
        !(apply(job.name, index, selectedSubtitle) || (selectedSubtitle && apply(job.name, index, 0)))) {
        if (error.isEmpty()) error = tr("Could not use the folder for clips. Choose another in Settings.");
        quick = false;
        emit changed();
        return;
    }
    launch(folder);
}

void ClipExport::markStart() {
    const double now = player.settledPosition();
    if (!canExport() || now >= player.duration) return;
    if (editing) return adjust(false, now);
    markedStart = qMax(0., now);
    if (markedEnd <= markedStart) markedEnd = -1;
    emit player.indicatorRequested("scissors", tr("Clip start · %1").arg(player.navigation.timestamp(markedStart)), -1);
}

void ClipExport::markEnd() {
    const double now = player.settledPosition();
    if (editing) return adjust(true, now);
    if (!canExport() || now <= qMax(0., markedStart)) {
        emit player.indicatorRequested("scissors", tr("Choose an end after the clip start"), -1);
        return;
    }
    markedStart = qMax(0., markedStart);
    markedEnd = qMin(player.duration, now);
    emit player.indicatorRequested("scissors", tr("Clip end · %1").arg(player.navigation.timestamp(markedEnd)), -1);
}

void ClipExport::prepare() {
    job = {};
    job.source = player.mediaPath();
    char *container = mpv_get_property_string(player.handle(), "file-format");
    job.indexed = !QByteArrayList{"mpegts", "mpeg"}.contains(QByteArray(container));
    mpv_free(container);
    job.range.duration = player.duration;
    job.range.start = markedStart >= 0 ? markedStart : qBound(0., player.settledPosition(), qMax(0., duration() - 1));
    job.range.end = markedEnd > start() ? markedEnd : qMin(duration(), start() + 30);
    job.name = QFileInfo(job.source).completeBaseName().left(40).replace(QRegularExpression(R"([\\/:*?"<>|])"), "-") + " clip";
    if (job.name.startsWith('.')) job.name.prepend("Clip ");
    int64_t stream = -1;
    if (player.hasVideo && mpv_get_property(player.handle(), "current-tracks/video/ff-index", MPV_FORMAT_INT64, &stream) >= 0)
        job.videoStream = int(stream);
    const auto audio = selectedAudio(player);
    job.externalAudio = audio.value("external").toString();
    job.audioStream = audio.value("stream", -1).toInt();
    if (job.audioStream < 0 && !job.externalAudio.isEmpty()) job.audioStream = 0;
    job.audioCodec = audio.value("codec").toString();
    audioTitle = audio.value("label").toString();
    modes.clear();
    for (auto mode : job.modes()) modes << title(mode);
    subtitles = {tr("No subtitles")};
    selectedSubtitle = 0;
    textTracks.clear();
    for (const auto &value : std::as_const(player.subtitleTracks)) {
        const auto track = value.toMap();
        const auto file = track.value("external").toString();
        auto codec = track.value("codec").toString();
        if (codec.isEmpty()) codec = QFileInfo(file).suffix();
        if (!ClipFormat::supportsText(codec) || (file.isEmpty() && track.value("stream", -1).toInt() < 0)) continue;
        textTracks << track;
        if (player.subtitles && track.value("selected").toBool()) selectedSubtitle = int(subtitles.size());
        subtitles << track.value("label").toString();
    }
    double fps = 0;
    mpv_get_property(player.handle(), "estimated-vf-fps", MPV_FORMAT_DOUBLE, &fps);
    step = fps >= 1 && fps <= 240 ? 1 / fps : 1./30.;
    output.clear();
    error = modes.isEmpty() ? tr("No supported media track selected.") : QString();
    progress = 0;
    emit prepared();
    emit rangeChanged();
    emit progressChanged();
}

void ClipExport::toggle() {
    if (editing) {
        stopPreview();
        // What the panel already showed needs no second report once it closes.
        if (!running()) {
            error.clear();
            output.clear();
        }
        if (player.mediaPath() == job.source) {
            markedStart = start();
            markedEnd = end();
        }
    } else if (!running()) {
        if (!canExport()) return;
        // Trimming moves the playhead on its own, which a loop would fight.
        player.abLoop.leave();
        pause(true);
        prepare();
    }
    player.clipEditing = editing = !editing;
    emit changed();
    emit availabilityChanged();
}

bool ClipExport::editable() const {
    return editing && !running() && output.isEmpty() && player.loaded && job.source == player.mediaPath();
}

QString ClipExport::thumbnail(double time) const {
    const auto encoded = job.source.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QString("image://history/%1/%2").arg(time, 0, 'f', 3).arg(QString::fromLatin1(encoded));
}

void ClipExport::pause(bool paused) {
    if (player.setPaused(paused) < 0) return;
    player.paused = paused;
    emit player.changed();
}

void ClipExport::beginTracking() {
    if (!editable()) return;
    // A press can precede the pause notification from mpv. Set it explicitly
    // so a held handle stops the preview even before the first drag event.
    if (previewing()) stopPreview();
    else pause(true);
}

void ClipExport::adjust(bool trailing, double time) {
    if (!editable()) return;
    job.range.adjust(trailing, time, step);
    scrub(trailing ? qMax(start(), end() - step) : start());
    emit rangeChanged();
}

void ClipExport::moveTo(double time) {
    if (!editable()) return;
    job.range.moveTo(time);
    scrub(start());
    emit rangeChanged();
}

void ClipExport::scrub(double time) {
    if (!editable()) return;
    stopPreview();
    if (!player.paused) pause(true);
    player.seekTo(time, time > player.position, false);
}

void ClipExport::preview() {
    if (previewing()) return stopPreview();
    if (!editable()) return;
    player.restoreDecoder();
    player.seekTo(start(), false, false);
    armed = false;
    elapsed.start();
    previewTimer.start();
    pause(false);
    emit changed();
}

void ClipExport::select(double from, double to) {
    job.range.start = from;
    job.range.end = to;
    emit rangeChanged();
}

void ClipExport::selectLine() {
    if (!editable()) return;
    stopPreview();
    player.settledPosition();
    const auto bounds = line();
    if (!bounds.valid()) {
        emit player.indicatorRequested("cc", tr("No subtitle line near the playhead"), -1);
        return;
    }
    select(bounds.start, bounds.end);
    // Keep the line's text with it.
    for (int i = 0; i < textTracks.size(); ++i)
        if (textTracks.at(i).toMap().value("selected").toBool()) emit subtitleSuggested(i + 1);
}

void ClipExport::selectLast(double seconds) {
    if (!editable() || !std::isfinite(seconds) || seconds <= 0) return;
    stopPreview();
    player.settledPosition();
    const auto bounds = last(seconds);
    if (!bounds.valid()) {
        emit player.indicatorRequested("scissors", tr("Move the playhead past the start first"), -1);
        return;
    }
    select(bounds.start, bounds.end);
}

void ClipExport::selectBookmarks() {
    if (!editable()) return;
    stopPreview();
    player.settledPosition();
    const auto bounds = surrounding();
    if (!bounds.valid()) {
        emit player.indicatorRequested("bookmark", tr("No bookmarks around the playhead"), -1);
        return;
    }
    select(bounds.start, bounds.end);
}

void ClipExport::stopPreview() {
    if (!previewing()) return;
    previewTimer.stop();
    pause(true);
    emit changed();
}

void ClipExport::updatePreview() {
    if (!editable() || (armed && player.paused) || (!armed && elapsed.elapsed() > 3000)) return stopPreview();
    double time = 0;
    if (player.seekState != Playback::SeekState::Landed || mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) < 0) return;
    if (!armed && (time < start() - .1 || time > start() + .75)) return;
    armed = true;
    if (!player.atEnd() && time < end() - step / 2) return;
    stopPreview();
    player.seekTo(qMax(start(), end() - step), false, false);
}

bool ClipExport::configure(QString name, int mode, int subtitle) {
    quick = false;
    return editable() && apply(name, mode, subtitle);
}

bool ClipExport::apply(QString name, int mode, int subtitle) {
    if (running() || mode < 0 || mode >= modes.size() || subtitle < 0 || subtitle >= subtitles.size()) return false;
    stopPreview();
    job.name = name.trimmed();
    job.mode = job.modes().at(mode);
    job.subtitle.clear();
    job.styled = job.copySrt = false;
    job.scanEnd = 0;
    if (subtitle > 0) {
        const auto track = textTracks.at(subtitle - 1).toMap();
        job.subtitle = track.value("external").toString();
        job.copySrt = SubtitleTiming::isSrtSidecar(track);
        auto codec = track.value("codec").toString().toLower();
        if (codec.isEmpty()) codec = QFileInfo(track.value("external").toString()).suffix().toLower();
        job.styled = codec == "ass" || codec == "ssa";
        job.subtitleStream = job.subtitle.isEmpty() ? track.value("stream").toInt() : -1;
        if (job.subtitle.isEmpty()) job.subtitle = job.source;
        timing = track.value("selected").toBool() ? player.timing() : player.record.subtitleTiming(track.value("key").toString());
        // Include cues shifted earlier, even when later corrections reverse that shift.
        double offset = 0, minimum = 0;
        for (double shift : std::as_const(timing.shifts)) minimum = qMin(minimum, offset += shift);
        job.scanEnd = qMax(.001, (end() - timing.offset - minimum) / timing.rate + .001);
    }
    error = job.validate();
    if (!error.isEmpty()) emit changed();
    return error.isEmpty();
}

void ClipExport::chooseFolder(QString name, int mode, int subtitle) {
    if (!configure(name, mode, subtitle)) return;
    const auto source = job.source;
    const auto directory = QFileDialog::getExistingDirectory(nullptr, tr("Choose a folder for the clip"));
    if (!directory.isEmpty() && source == job.source) exportTo(directory, name, mode, subtitle);
}

void ClipExport::exportTo(const QString &directory, QString name, int mode, int subtitle) {
    if (configure(name, mode, subtitle)) launch(directory);
}

void ClipExport::launch(const QString &directory) {
    staging = std::make_unique<JobFolder>(QDir(directory).filePath(".player-clip-XXXXXX"));
    if (!staging->isValid()) {
        error = tr("Could not create a folder for this clip. %1").arg(staging->errorString());
        staging.reset();
        emit changed();
        return;
    }
    cancelling = false;
    log.clear();
    progress = 0;
    emit progressChanged();
    emit changed();
    emit availabilityChanged();
    job.lead = 0;
    job.steadyQuality = stuck = false;
    phase = CheckEncoder;
    process.start("ffmpeg", ClipFormat::encoderCheck());
    watch.start();
    checkLimit.start();
}

void ClipExport::next(bool success) {
    checkLimit.stop();
    const auto printed = process.readAllStandardOutput();
    if (phase == CheckEncoder)
        job.steadyQuality = success || ClipFormat::answeredEncoderCheck(printed) ? ClipFormat::needsSteadyQuality(printed)
                                                                                 : ClipFormat::steadyByDefault;
    if (phase != Export) {
        const bool found = phase == CheckKeyframe && ClipFormat::foundKeyframe(printed);
        phase = !found && job.extendLead() ? CheckKeyframe : Export;
        if (phase == Export) runs = job.exports(QDir(staging->path()));
        finished = 0;
    } else finished = soundShare;
    log.clear();
    process.start("ffmpeg", phase == CheckKeyframe ? job.keyframeCheck() : runs.takeFirst());
    watch.start();
}

void ClipExport::finish(bool success) {
    if (!running()) return;
    watch.stop();
    checkLimit.stop();
    if (cancelling) error = tr("Export cancelled.");
    else if (stuck) error = tr("Could not export the clip. FFmpeg stopped responding. Try a slightly different start or end.");
    else if (!success) error = tr("Could not export the clip. %1").arg(QString::fromUtf8(log).trimmed());
    else if (!job.subtitle.isEmpty()) {
        const QString kind = job.styled ? ".ass" : ".srt";
        QFile input(staging->filePath(".subtitle-source" + kind)), text(staging->filePath(job.name + kind));
        if (!input.open(QFile::ReadOnly)) error = input.errorString();
        else {
            const auto source = input.readAll();
            auto srt = job.styled ? timing.retimeAss(source, start(), end()) : timing.retimeSrt(source, start(), end());
            if (!job.copySrt && !job.styled) srt = ClipFormat::withoutFonts(srt);
            // A one-click export keeps its media when no line falls in its range.
            if (srt.isEmpty() && quick) {
                if (!input.remove()) error = tr("Could not save the clip’s subtitles.");
                job.subtitle.clear();
            } else if (srt.isEmpty()) error = tr("No subtitles in this selection. Choose a different range or No subtitles.");
            else if (!input.remove() || !text.open(QFile::WriteOnly | QFile::NewOnly) ||
                     text.write(srt) != srt.size() || !text.flush())
                error = tr("Could not save the clip’s subtitles.");
        }
    }
    if (error.isEmpty()) {
        output = job.publish(*staging);
        if (output.isEmpty()) error = tr("Could not save all exported files. Check the folder and available disk space.");
        else progress = 1;
    }
    staging.reset();
    quick = false;
    if (job.source != player.mediaPath() && editing) toggle();
    emit progressChanged();
    emit changed();
    emit availabilityChanged();
}

void ClipExport::cancel() {
    if (!running()) return;
    cancelling = true;
    process.kill();
}

void ClipExport::reveal() const {
    if (!output.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(output));
}

void ClipExport::dismiss() {
    if (running()) return;
    error.clear();
    output.clear();
    emit changed();
}
