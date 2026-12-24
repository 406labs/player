#include "LocalTranscription.h"
#include "TranscriptionLanguage.h"
#include "TranscriptionCues.h"
#include "WhisperProcess.h"
#include <QDateTime>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStorageInfo>
#include <cmath>
#include <limits>

namespace {
constexpr qint64 samplesPerSecond = 16000;
constexpr qint64 maxSamples = std::numeric_limits<int>::max() - 60 * samplesPerSecond;

QString identity(const QString &path) {
    const QFileInfo file(path);
    if (!file.isFile() || !file.isReadable()) return {};
    return file.canonicalFilePath() + ":" + QString::number(file.size()) + ":" +
           QString::number(file.lastModified().toMSecsSinceEpoch());
}

QString helperFailure(const QString &code, const QString &likely) {
    if (code == "language") {
        if (TranscriptionLanguage::codes().contains(likely))
            return QObject::tr("The audio may be %1. Choose a spoken language and try again.").arg(TranscriptionLanguage::name(likely));
        return QObject::tr("Couldn’t identify the speech. Choose a spoken language and try again.");
    }
    if (code == "missing") return QObject::tr("The transcription helper is missing. Reinstall Player and try again.");
    if (code == "model" || code == "changed")
        return QObject::tr("The model is unavailable or changed. Check it in Settings and try again.");
    if (code == "silence") return QObject::tr("No speech found. Check the selected audio and language.");
    if (code == "detector") return QObject::tr("Check the Silero model in Settings or use Standard.");
    if (code == "invalid") return QObject::tr("The subtitles have invalid text or timing. Try a different model.");
    if (code == "memory") return QObject::tr("Not enough memory. Try a smaller model.");
    if (code == "audio") return QObject::tr("Couldn’t read the extracted audio. Try a shorter video.");
    if (code == "backend") return QObject::tr("Couldn’t start the transcription engine. Try a smaller model.");
    if (code == "write") return QObject::tr("Couldn’t write the subtitles. Check free disk space and try again.");
    return QObject::tr("Transcription stopped. Check the model or try a smaller one.");
}
}

struct LocalTranscription::Job {
    QString video, source, audio, language, modelId;
    TranscriptionModels::File model, detector;
    int stream = -1;
    bool enhanced = false, warning = false;
    std::unique_ptr<QTemporaryDir> stage;
};

LocalTranscription::LocalTranscription(TranscriptionModels &models, QString helper, QString cache)
    : models(models), helper(helper.isEmpty() ? WhisperProtocol::executable() : helper),
      cache(cache.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/Transcriptions" : cache) {
    connect(qApp, &QCoreApplication::aboutToQuit, this, &LocalTranscription::clear);
}

LocalTranscription::~LocalTranscription() { stop(); }

QVariantList LocalTranscription::languages() const {
    auto codes = TranscriptionLanguage::codes();
    std::sort(codes.begin(), codes.end(), [](const auto &a, const auto &b) {
        return TranscriptionLanguage::name(a) < TranscriptionLanguage::name(b);
    });
    QVariantList result{QVariantMap{{"name", tr("Auto")}, {"code", "auto"}}};
    for (const auto &code : codes)
        result.append(QVariantMap{{"name", TranscriptionLanguage::name(code)}, {"code", code}});
    return result;
}

void LocalTranscription::setSource(const QString &video, bool hasVideo, double duration, const QVariantList &tracks) {
    QVariantMap selected;
    for (const auto &track : tracks) {
        const auto fields = track.toMap();
        if (!fields.value("selected").toBool()) continue;
        if (!selected.isEmpty()) { selected.clear(); break; }
        selected = fields;
    }
    const auto path = hasVideo ? video : QString();
    if (media != path || audio.value("trackId") != selected.value("trackId") ||
        audio.value("stream") != selected.value("stream") || audio.value("external") != selected.value("external")) {
        stop();
    }
    audio = selected;
    media = path;
    seconds = duration;
    emit changed();
}

QString LocalTranscription::unavailable() const {
    if (!QFileInfo(media).isFile()) return tr("Open a local video to generate subtitles.");
    if (audio.isEmpty()) return tr("Select an audio track with speech first.");
    if (audio.value("stream", -1).toInt() < 0) return tr("Can’t identify this audio stream. Select another track.");
    const auto external = audio.value("external").toString();
    if (!external.isEmpty() && !QFileInfo(external).isFile()) return tr("The selected audio file isn’t available.");
    return {};
}

void LocalTranscription::clear() {
    media.clear();
    audio.clear();
    stop();
}

void LocalTranscription::cancel() { stop(); }

void LocalTranscription::stop(const QString &reason) {
    // Invalidate first. Killing a child may synchronously deliver finished().
    auto retired = std::move(job);
    if (auto *process = std::exchange(child, nullptr)) {
        process->disconnect(this);
        if (process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(-1);
        }
        process->deleteLater();
    }
    if (retired) models.setInUse({}, false);
    message.clear();
    failure = reason;
    fraction = -1;
    emit changed();
}

bool LocalTranscription::current() const {
    return job && job->video == identity(media) && job->audio == identity(job->source) &&
           job->model.current() && (!job->enhanced || job->detector.current());
}

void LocalTranscription::start(const QString &id, bool enhanced, const QString &language) {
    if (busy()) return;
    if (!available()) { stop(unavailable()); return; }
    if (language != "auto" && !TranscriptionLanguage::codes().contains(language)) {
        stop(tr("Choose the spoken language."));
        return;
    }
    if (models.busy()) { stop(tr("Wait for the model to finish preparing.")); return; }
    auto next = std::make_unique<Job>();
    next->model = models.resolve(id);
    next->modelId = id;
    next->enhanced = enhanced;
    if (enhanced) next->detector = models.resolve("silero");
    if (id == "silero" || next->model.path.isEmpty() || (enhanced && next->detector.path.isEmpty())) {
        stop(tr("Download or link the required models in Settings."));
        return;
    }
    next->video = identity(media);
    next->source = audio.value("external").toString();
    if (next->source.isEmpty()) next->source = media;
    next->audio = identity(next->source);
    next->stream = audio.value("stream").toInt();
    if (next->video.isEmpty() || next->audio.isEmpty()) { stop(tr("Can’t read this video or audio track.")); return; }
    next->language = language == "auto" ? TranscriptionLanguage::tag(audio.value("lang").toString()) : language;
    if (next->language.isEmpty()) next->language = "auto";
    job = std::move(next);
    models.setInUse(id, enhanced);
    failure.clear();
    extract();
}

void LocalTranscription::extract() {
    if (!std::isfinite(seconds) || seconds <= 0 || seconds * samplesPerSecond > maxSamples) {
        stop(tr("This video has an unknown duration or is too long to transcribe."));
        return;
    }
    job->stage = std::make_unique<QTemporaryDir>(QDir::tempPath() + "/player-speech-XXXXXX");
    if (!job->stage->isValid()) { stop(tr("Can’t create a temporary folder for the audio.")); return; }
    const QStorageInfo storage(job->stage->path());
    if (storage.isValid() && storage.bytesAvailable() >= 0 && storage.bytesAvailable() < seconds * samplesPerSecond * 2 + 1048576) {
        stop(tr("Free disk space for the temporary audio and try again."));
        return;
    }
    message = tr("Preparing audio…");
    fraction = -1;
    auto *ffmpeg = child = new QProcess(this);
    ffmpeg->setWorkingDirectory(job->stage->path());
    ffmpeg->setStandardErrorFile(QProcess::nullDevice());
    ffmpeg->setStandardOutputFile(QProcess::nullDevice());
    connect(ffmpeg, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) stop(tr("Couldn’t start FFmpeg. Check the Player installation."));
    });
    connect(ffmpeg, &QProcess::finished, this, [this, ffmpeg](int code, QProcess::ExitStatus status) {
        child = nullptr;
        ffmpeg->deleteLater();
        if (!current()) { stop(tr("The video, audio or model changed. Try again.")); return; }
        const auto size = QFileInfo(job->stage->filePath("audio.pcm")).size();
        if (status != QProcess::NormalExit || code || size < 2 || size % 2 || size > 2 * maxSamples) {
            stop(tr("Couldn’t prepare this audio track. Check the source and available disk space."));
            return;
        }
        decode();
    });
    // Keep stream offsets and timestamp gaps on the video clock. An mpv
    // track id is local to the track type, not an FFmpeg stream index.
    ffmpeg->start("ffmpeg", {"-nostdin", "-v", "error", "-xerror", "-threads", "2", "-protocol_whitelist", "file",
        "-copyts", "-start_at_zero", "-i", job->source, "-map", QString("0:%1").arg(job->stream), "-vn", "-sn", "-dn",
        "-af", "aresample=16000:async=1:first_pts=0", "-ac", "1", "-ar", "16000", "-t", QString::number(seconds, 'f', 3),
        "-f", "s16le", "audio.pcm"});
    emit changed();
}

void LocalTranscription::decode() {
    auto *process = new WhisperProcess(this);
    child = process;
    process->setWorkingDirectory(job->stage->path());
    message = tr("Loading model…");
    connect(process, &WhisperProcess::updated, this, [this, process] {
        const auto &event = process->events;
        if (event.pass) {
            message = job->enhanced ? tr("Transcribing · Pass %1 of 2").arg(event.pass) : tr("Transcribing…");
            fraction = event.percent / 100.0;
        } else if (job->language == "auto") message = tr("Identifying the spoken language…");
        emit changed();
    });
    connect(process, &WhisperProcess::complete, this, [this, process](const QString &error) {
        child = nullptr;
        process->deleteLater();
        const auto &result = process->events;
        if (!error.isEmpty()) { stop(helperFailure(error, result.language)); return; }
        if (!current()) { stop(tr("The video, audio or model changed. Try again.")); return; }
        if (result.family != job->modelId || !TranscriptionLanguage::codes().contains(result.language) ||
            (job->language != "auto" && job->language != result.language)) {
            stop(tr("The transcription result didn’t match the request. Try again."));
            return;
        }
        job->warning = result.warning;
        finish(result.language);
    });
    process->run(helper, {{"action", "transcribe"}, {"model", job->model.path},
        {"digest", QString::fromLatin1(job->model.sha)}, {"language", job->language}, {"enhanced", job->enhanced},
        {"detector", job->detector.path}, {"detectorDigest", QString::fromLatin1(job->detector.sha)}});
    emit changed();
}

void LocalTranscription::finish(const QString &) {
    QFile file(job->stage->filePath("result.srt"));
    if (!file.open(QFile::ReadOnly) ||
        !TranscriptionCues::valid(file.read(TranscriptionCues::maxBytes + 1), qRound(seconds * 1000))) {
        stop(tr("No subtitles were produced. Check the audio and language."));
        return;
    }
    file.close();
    const bool warning = job->warning;
    stop();
    if (warning) {
        message = tr("Some repeated lines couldn’t be checked and were kept.");
        emit changed();
    }
    emit generated();
}
