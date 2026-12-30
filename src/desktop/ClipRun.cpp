#include "ClipRun.h"
#include "MediaExtraction.h"

ClipRun::ClipRun(Done done) : done(std::move(done)) {
    checkLimit.setSingleShot(true);
    checkLimit.setInterval(5000);
    connect(&checkLimit, &QTimer::timeout, this, [this] { next(false); });
    connect(&watch, &ClipWatch::stuck, this, [this] {
        end(tr("Could not export the clip. FFmpeg stopped responding. Try a slightly different start or end."));
    });
}

ClipRun::~ClipRun() { MediaExtraction::stop(process, std::move(folder)); }

QString ClipRun::start(const ClipFormat &format, const QString &directory) {
    folder = std::make_unique<JobFolder>(QDir(directory).filePath(".player-clip-XXXXXX"));
    if (!folder->isValid()) {
        const auto error = tr("Could not create a folder for this clip. %1").arg(folder->errorString());
        folder.reset();
        return error;
    }
    clip = format;
    clip.lead = 0;
    clip.steadyQuality = false;
    progress = finished = 0;
    phase = CheckEncoder;
    checkLimit.start();
    run(ClipFormat::encoderCheck());
    return {};
}

void ClipRun::run(const QStringList &arguments) {
    MediaExtraction::stop(process);
    log.clear();
    process = new MediaProcess(this);
    connect(process, &MediaProcess::readyReadStandardOutput, this, &ClipRun::read);
    connect(process, &MediaProcess::readyReadStandardError, this, [this] {
        log = (log + process->readAllStandardError()).right(2000);
    });
    connect(process, &MediaProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
#ifdef Q_OS_LINUX
        const auto reason = tr("FFmpeg could not start. Install FFmpeg with your package manager and try again.");
#else
        const auto reason = tr("FFmpeg could not start. Check that it is installed.");
#endif
        end(tr("Could not export the clip. %1").arg(reason));
    });
    connect(process, &MediaProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        const bool success = code == 0 && status == QProcess::NormalExit;
        if (phase != Export || (success && !runs.isEmpty())) next(success);
        else end(success ? QString() : tr("Could not export the clip. %1").arg(QString::fromUtf8(log).trimmed()));
    });
    // Before FFmpeg, as that can fail at once.
    watch.start(*process);
    MediaExtraction::start(process, "ffmpeg", arguments);
}

void ClipRun::read() {
    if (phase != Export) return;
    // Whoever hears about the progress may cancel.
    while (process && process->canReadLine()) {
        const auto line = process->readLine();
        watch.progress(line);
        if (!line.startsWith("out_time_us=")) continue;
        const bool last = runs.isEmpty();
        const double length = clip.range.end - clip.range.start, span = last ? qMax(length, clip.scanEnd) : length;
        const double part = qBound(0., line.mid(12).toDouble() / 1000000 / span, 1.);
        const double next = finished + ((last ? .99 : soundShare) - finished) * part;
        if (next <= progress) continue;
        progress = next;
        emit progressed(progress);
    }
}

void ClipRun::next(bool success) {
    checkLimit.stop();
    const auto printed = process->readAllStandardOutput();
    if (phase == CheckEncoder)
        clip.steadyQuality = success || ClipFormat::answeredEncoderCheck(printed) ? ClipFormat::needsSteadyQuality(printed)
                                                                                  : ClipFormat::steadyByDefault;
    if (phase != Export) {
        const bool found = phase == CheckKeyframe && ClipFormat::foundKeyframe(printed);
        phase = !found && clip.extendLead() ? CheckKeyframe : Export;
        if (phase == Export) runs = clip.exports(QDir(folder->path()));
        finished = 0;
    } else finished = soundShare;
    run(phase == CheckKeyframe ? clip.keyframeCheck() : runs.takeFirst());
}

void ClipRun::cancel() {
    if (running()) end(tr("Export cancelled."));
}

void ClipRun::end(const QString &error) {
    watch.stop();
    checkLimit.stop();
    auto files = std::move(folder);
    // An FFmpeg that still runs keeps the folder until it has ended.
    MediaExtraction::stop(process, error.isEmpty() ? nullptr : std::move(files));
    done(error, std::move(files));
}
