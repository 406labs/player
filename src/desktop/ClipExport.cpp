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
    connect(&player, &Playback::mediaChanging, this, [this] {
        if (editing) toggle();
        markedStart = markedEnd = -1;
    });
    previewTimer.setInterval(30);
    connect(&previewTimer, &QTimer::timeout, this, &ClipExport::updatePreview);
    connect(&process, &QProcess::readyReadStandardOutput, this, [this] {
        while (process.canReadLine()) {
            const auto line = process.readLine();
            if (!line.startsWith("out_time_us=")) continue;
            const double span = qMax(end() - start(), job.scanEnd);
            const double next = qMin(.99, line.mid(12).toDouble() / 1000000 / span);
            if (next <= progress) continue;
            progress = next;
            emit progressChanged();
        }
    });
    connect(&process, &QProcess::readyReadStandardError, this, [this] {
        log = (log + process.readAllStandardError()).right(2000);
    });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
#ifdef Q_OS_LINUX
        log = tr("FFmpeg could not start. Install FFmpeg with your package manager and try again.").toUtf8();
#else
        log = tr("FFmpeg could not start. Check that it is installed.").toUtf8();
#endif
        finish(false);
    });
    connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit);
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
    return !editing && !running() && canExport() && surrounding().valid();
}

void ClipExport::betweenBookmarks() {
    if (!canUseBookmarks()) return;
    const auto bounds = surrounding();
    markedStart = bounds.start;
    markedEnd = bounds.end;
    toggle();
}

bool ClipExport::ready() {
    if (!canExport()) return false;
    if (!running()) return true;
    emit player.indicatorRequested("scissors", tr("Wait for the current export to finish"), -1);
    return false;
}

void ClipExport::openRange(double from, double to, bool audio) {
    if (editing) toggle();
    markedStart = from;
    markedEnd = to;
    preferAudio = audio;
    toggle();
    preferAudio = false;
}

void ClipExport::subtitleLine() {
    if (!ready()) return;
    auto *mpv = player.handle();
    double first = 0, last = 0, speed = 1, delay = 0;
    if (!player.subtitles || mpv_get_property(mpv, "sub-start", MPV_FORMAT_DOUBLE, &first) < 0 ||
        mpv_get_property(mpv, "sub-end", MPV_FORMAT_DOUBLE, &last) < 0) {
        emit player.indicatorRequested("cc", tr("No subtitle line on screen"), -1);
        return;
    }
    // mpv reports the line's own times. The screen shows them after the track's timing corrections.
    mpv_get_property(mpv, "sub-speed", MPV_FORMAT_DOUBLE, &speed);
    mpv_get_property(mpv, "sub-delay", MPV_FORMAT_DOUBLE, &delay);
    const double from = qMax(0., first * speed + delay), to = qMin(player.duration, last * speed + delay);
    if (!std::isfinite(from) || !std::isfinite(to) || to <= from) {
        emit player.indicatorRequested("cc", tr("No subtitle line on screen"), -1);
        return;
    }
    openRange(from, to, true);
}

void ClipExport::lastSeconds(double seconds) {
    if (!std::isfinite(seconds) || seconds <= 0 || !ready()) return;
    const double to = qMin(player.duration, player.position);
    if (to <= 0) {
        emit player.indicatorRequested("scissors", tr("Play part of the file first"), -1);
        return;
    }
    openRange(qMax(0., to - seconds), to, false);
}

void ClipExport::markStart() {
    if (!canExport() || player.position >= player.duration) return;
    if (editing) return adjust(false, player.position);
    markedStart = qMax(0., player.position);
    if (markedEnd <= markedStart) markedEnd = -1;
    emit player.indicatorRequested("scissors", tr("Clip start · %1").arg(player.navigation.timestamp(markedStart)), -1);
}

void ClipExport::markEnd() {
    if (editing) return adjust(true, player.position);
    if (!canExport() || player.position <= qMax(0., markedStart)) {
        emit player.indicatorRequested("scissors", tr("Choose an end after the clip start"), -1);
        return;
    }
    markedStart = qMax(0., markedStart);
    markedEnd = qMin(player.duration, player.position);
    emit player.indicatorRequested("scissors", tr("Clip end · %1").arg(player.navigation.timestamp(markedEnd)), -1);
}

void ClipExport::prepare() {
    job = {};
    job.source = player.mediaPath();
    job.range.duration = player.duration;
    job.range.start = markedStart >= 0 ? markedStart : qBound(0., player.position, qMax(0., duration() - 1));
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
    audioTitle = audio.value("label").toString();
    const QStringList titles{tr("Video + audio · one file"), tr("Video only"), tr("Audio only"),
                             tr("Video and audio · separate files")};
    modes.clear();
    for (auto mode : job.modes()) modes << titles.at(mode);
    selectedMode = preferAudio ? qMax(0, int(job.modes().indexOf(ClipFormat::Audio))) : 0;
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
        if (player.mediaPath() == job.source) {
            markedStart = start();
            markedEnd = end();
        }
    } else if (!running()) {
        if (!canExport()) return;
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

void ClipExport::stopPreview() {
    if (!previewing()) return;
    previewTimer.stop();
    pause(true);
    emit changed();
}

void ClipExport::updatePreview() {
    if (!editable() || (armed && player.paused) || (!armed && elapsed.elapsed() > 3000)) return stopPreview();
    int seeking = 0, eof = 0;
    double time = 0;
    mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking);
    if (seeking || mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) < 0) return;
    if (!armed && (time < start() - .1 || time > start() + .75)) return;
    armed = true;
    mpv_get_property(player.handle(), "eof-reached", MPV_FORMAT_FLAG, &eof);
    if (!eof && time < end() - step / 2) return;
    stopPreview();
    player.seekTo(qMax(start(), end() - step), false, false);
}

bool ClipExport::configure(QString name, int mode, int subtitle) {
    if (!editable() || mode < 0 || mode >= modes.size() || subtitle < 0 || subtitle >= subtitles.size()) return false;
    stopPreview();
    job.name = name.trimmed();
    job.mode = job.modes().at(mode);
    job.subtitle.clear();
    job.scanEnd = 0;
    if (subtitle > 0) {
        const auto track = textTracks.at(subtitle - 1).toMap();
        job.subtitle = track.value("external").toString();
        job.copySrt = SubtitleTiming::isSrtSidecar(track);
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
    if (!configure(name, mode, subtitle)) return;
    staging = std::make_unique<QTemporaryDir>(QDir(directory).filePath(".player-clip-XXXXXX"));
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
    process.start("ffmpeg", job.arguments(QDir(staging->path())));
}

void ClipExport::finish(bool success) {
    if (!running()) return;
    if (cancelling) error = tr("Export cancelled.");
    else if (!success) error = tr("Could not export the clip. %1").arg(QString::fromUtf8(log).trimmed());
    else if (!job.subtitle.isEmpty()) {
        QFile input(staging->filePath(".subtitle-source.srt")), text(staging->filePath(job.name + ".srt"));
        if (!input.open(QFile::ReadOnly)) error = input.errorString();
        else {
            const auto srt = timing.retimeSrt(input.readAll(), start(), end());
            if (srt.isEmpty()) error = tr("No subtitles in this selection. Choose a different range or No subtitles.");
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
