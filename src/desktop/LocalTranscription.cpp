#include "LocalTranscription.h"
#include "TranscriptionLanguage.h"
#include "TranscriptionCues.h"
#include "WhisperProcess.h"
#include <QJsonArray>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStorageInfo>
#include <cmath>
#include <limits>
#include <utility>

namespace {
constexpr qint64 samplesPerSecond = 16000;
constexpr qint64 maxSamples = std::numeric_limits<int>::max() - 60 * samplesPerSecond;

QString checksum(const QJsonArray &fields) {
    const auto encoded = QJsonDocument(fields).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(encoded, QCryptographicHash::Sha256).toHex());
}

QString copiedFile(const QString &folder, const QString &media, const GeneratedSubtitle &track, const QByteArray &srt) {
    const QDir dir(folder);
    QTemporaryFile staged(dir.filePath(".player-XXXXXX"));
    // Linux may use an unnamed inode. Give it a name while open so a
    // collision can be retried on Qt versions that close it on rename.
    if (!staged.open() || staged.fileName().isEmpty() || staged.write(srt) != srt.size() || !staged.flush()) return {};
    staged.close();
    const auto base = QFileInfo(media).completeBaseName() + "." + track.title();
    for (int i = 1; i <= 1000; ++i) {
        const auto suffix = i == 1 ? QString() : QString(" (%1)").arg(i);
        const auto destination = dir.filePath(base + suffix + "." + track.language + ".srt");
        if (QFileInfo::exists(destination)) continue;
        // Same-volume, no-replace rename. A concurrent writer can win the
        // name between checking it and publishing our copy.
        if (staged.rename(destination)) {
            staged.setAutoRemove(false);
            return QFileInfo(destination).canonicalFilePath();
        }
        const QFileInfo collision(destination);
        if (!collision.exists() && !collision.isSymLink()) return {};
    }
    return {};
}

QString helperFailure(const QString &code, const QString &likely) {
    if (code == "unsupported-language")
        return QObject::tr("For Cantonese, choose Large v3 Turbo Q5 or Large v3.");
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
    QString source, language, modelId;
    GeneratedSubtitle result;
    TranscriptionModels::File model, detector;
    int stream = -1;
    bool select = true, downloading = false;
    std::unique_ptr<QTemporaryDir> stage;

    QString recipe(const QString &resolved) const {
        return checksum({"whisper.cpp-1.9.6", "beam-dtw-layout-1", result.source, stream, resolved,
                         QString::fromLatin1(model.sha), result.enhanced, QString::fromLatin1(detector.sha)});
    }
};

LocalTranscription::LocalTranscription(TranscriptionModels &catalog, const PlaybackRecord &record, Attach attach,
                                       QString helper, QString cache)
    : models(catalog), record(record), attach(std::move(attach)),
      helper(helper.isEmpty() ? WhisperProtocol::executable() : helper),
      cache(cache.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/Transcriptions" : cache) {
    connect(qApp, &QCoreApplication::aboutToQuit, this, &LocalTranscription::clear);
    connect(&models, &TranscriptionModels::transferred, this, [this] {
        if (job && job->downloading) emit changed();
    });
    connect(&models, &TranscriptionModels::changed, this, [this] {
        if (!job || !job->downloading || models.busy()) return;
        job->downloading = false;
        if (!models.error().isEmpty() || models.missing(job->modelId, job->result.enhanced).value("bytes").toLongLong() > 0)
            stop(models.error()); // Cancelling in Settings ends the pending job too.
        else prepare();
    });
}

LocalTranscription::~LocalTranscription() { stop(); }

QString LocalTranscription::audioLanguage() const {
    const auto tag = TranscriptionLanguage::tag(audio.value("lang").toString());
    return tag.isEmpty() ? QStringLiteral("auto") : tag;
}

QString LocalTranscription::languageIssue(const QString &model, const QString &language) const {
    if (language == "yue" && (model == "base" || model == "small"))
        return helperFailure("unsupported-language", {});
    return {};
}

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
    if (media == path && audio == selected && duration == seconds) return;
    if (media != path || audio.value("trackId") != selected.value("trackId") ||
        audio.value("stream") != selected.value("stream") || audio.value("external") != selected.value("external")) {
        last = {};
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
    last = {};
    media.clear();
    audio.clear();
    stop();
}

QString LocalTranscription::status() const {
    return job && job->downloading ? models.status() : message;
}

double LocalTranscription::progress() const {
    return job && job->downloading ? models.progress() : fraction;
}

void LocalTranscription::cancel() { stop(); }

void LocalTranscription::subtitleChosen() {
    if (job) job->select = false;
}

void LocalTranscription::stop(const QString &reason) {
    auto retired = std::move(job);
    WhisperProtocol::reap(std::exchange(child, nullptr), this);
    if (retired && retired->downloading) models.cancel();
    else if (retired) models.setInUse({}, false);
    message.clear();
    failure = reason;
    fraction = -1;
    emit changed();
}

bool LocalTranscription::current() const {
    return job && job->result.current(media) &&
           job->model.current() && (!job->result.enhanced || job->detector.current());
}

void LocalTranscription::start(const QString &id, bool enhanced, const QString &language, const QStringList &approved) {
    if (busy()) return;
    if (!available()) { stop(unavailable()); return; }
    if (language != "auto" && !TranscriptionLanguage::codes().contains(language)) {
        stop(tr("Choose the spoken language."));
        return;
    }
    const auto spoken = language == "auto" ? audioLanguage() : language;
    const auto issue = languageIssue(id, spoken);
    if (!issue.isEmpty()) { stop(issue); return; }
    if (models.busy()) { stop(tr("Wait for the model to finish preparing.")); return; }
    const auto missing = models.missing(id, enhanced);
    const auto ids = missing.value("ids").toStringList();
    if (id == "silero" || missing.isEmpty() || (!ids.isEmpty() && ids != approved)) {
        stop(tr("Download or link the required models in Settings."));
        return;
    }
    auto next = std::make_unique<Job>();
    next->modelId = id;
    next->result.externalAudio = audio.value("external").toString();
    next->result.source = GeneratedSubtitle::fingerprint(media, next->result.externalAudio);
    next->result.enhanced = enhanced;
    next->source = next->result.externalAudio.isEmpty() ? media : next->result.externalAudio;
    next->stream = audio.value("stream").toInt();
    if (next->result.source.isEmpty()) { stop(tr("Can’t read this video or audio track.")); return; }
    next->language = spoken;
    last = {};
    job = std::move(next);
    failure.clear();
    // Keep the original audio and subtitle choice for the whole operation,
    // including a first-use download that continues with the panel hidden.
    if (!ids.isEmpty()) {
        job->downloading = true;
        models.download(ids);
    } else prepare();
}

void LocalTranscription::prepare() {
    job->model = models.resolve(job->modelId);
    if (job->result.enhanced) job->detector = models.resolve("silero");
    if (!current()) { stop(tr("The video, audio or model changed. Try again.")); return; }
    models.setInUse(job->modelId, job->result.enhanced);
    if (!reuse()) extract();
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
            message = job->result.enhanced ? tr("Transcribing · Pass %1 of 2").arg(event.pass) : tr("Transcribing…");
            fraction = event.progress(job->result.enhanced);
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
        job->result.warning = result.warning;
        finish(result.language);
    });
    process->run(helper, {{"action", "transcribe"}, {"model", job->model.path},
        {"digest", QString::fromLatin1(job->model.sha)}, {"language", job->language}, {"enhanced", job->result.enhanced},
        {"detector", job->detector.path}, {"detectorDigest", QString::fromLatin1(job->detector.sha)}});
    emit changed();
}

bool LocalTranscription::reuse() {
    const auto entries = record.generatedSubtitles();
    if (job->language == "auto") {
        job->result.detection = checksum({"samples-1", job->result.source, job->stream, QString::fromLatin1(job->model.sha)});
        for (const auto &entry : entries) {
            if (entry.detection == job->result.detection && TranscriptionLanguage::codes().contains(entry.language)) {
                job->language = entry.language;
                break;
            }
        }
        if (job->language == "auto") return false;
    }
    auto entry = entries.value(job->recipe(job->language));
    if (entry.language != job->language || !entry.current(media)) return false;
    auto bytes = entry.read(entry.path);
    if (bytes.isEmpty() && entry.path != entry.cache) {
        entry.path = entry.cache;
        bytes = entry.read(entry.path);
    }
    if (!TranscriptionCues::valid(bytes, qRound(seconds * 1000))) return false;
    if (!job->result.detection.isEmpty()) entry.detection = job->result.detection;
    publish(entry);
    return true;
}

void LocalTranscription::finish(const QString &language) {
    QFile file(job->stage->filePath("result.srt"));
    if (!file.open(QFile::ReadOnly)) { stop(helperFailure("invalid", {})); return; }
    const auto bytes = file.read(TranscriptionCues::maxBytes + 1);
    file.close();
    if (!TranscriptionCues::valid(bytes, qRound(seconds * 1000))) {
        stop(helperFailure("invalid", {}));
        return;
    }
    auto result = job->result;
    result.id = job->recipe(language);
    result.language = language;
    result.sha = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    const auto path = QDir(cache).filePath(result.id + ".srt");
    QSaveFile output(path);
    if (QFileInfo(path).isSymLink() || !QDir().mkpath(cache) || !output.open(QFile::WriteOnly) ||
        output.write(bytes) != bytes.size() || !current() || !output.commit()) {
        stop(tr("Couldn’t cache subtitles. Check the disk and source, then try again."));
        return;
    }
    result.cache = result.path = QFileInfo(path).canonicalFilePath();
    publish(result);
}

void LocalTranscription::publish(GeneratedSubtitle result) {
    if (!current()) { stop(tr("The video, audio or model changed. Try again.")); return; }
    if (!attach(result, job->select)) { stop(tr("Couldn’t load the generated subtitles. Try again.")); return; }
    last = std::move(result);
    stop();
    if (last.warning) {
        message = tr("Some repeated lines couldn’t be checked and were kept.");
        emit changed();
    }
    emit generated();
}

QString LocalTranscription::resultTitle() const {
    return last.path.isEmpty() ? QString() : last.title() + QStringLiteral(" · ") + TranscriptionLanguage::name(last.language);
}

void LocalTranscription::saveBeside() {
    saveTo(QUrl::fromLocalFile(QFileInfo(media).absolutePath()));
}

void LocalTranscription::saveTo(const QUrl &folder) {
    if (busy() || last.path.isEmpty() || saved()) return;
    const auto bytes = last.read(last.cache);
    if (!last.current(media) || bytes.isEmpty()) {
        failure = tr("The source or subtitles changed. Generate subtitles again.");
    } else {
        auto copy = last;
        copy.path = folder.isLocalFile() ? copiedFile(folder.toLocalFile(), media, last, bytes) : QString();
        if (copy.path.isEmpty()) failure = tr("Couldn’t save a copy. Choose a writable folder and retry.");
        else if (!copy.current(media) || !attach(copy, false))
            failure = tr("The copy was saved, but Player couldn’t switch to it. The cached track is still available.");
        else {
            last = std::move(copy);
            failure.clear();
        }
    }
    emit changed();
}
