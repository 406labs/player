#include "LocalTranscription.h"
#include "FinishedFiles.h"
#include "JobFolder.h"
#include "MediaExtraction.h"
#include "TranscriptionLanguage.h"
#include "TranscriptionCues.h"
#include "WhisperProcess.h"
#include <QJsonArray>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUuid>
#include <algorithm>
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
    if (code == "detector") return QObject::tr("Check the Silero model in Settings or turn off the extra pass.");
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
    // On its way to the owner.
    std::optional<GeneratedSubtitle> ready;
    QJsonObject tuning;
    TranscriptionModels::File model, detector;
    int stream = -1;
    bool select = true, several = false;
    std::unique_ptr<JobFolder> stage;

    QString recipe(const QStringList &languages) const {
        return checksum({"whisper.cpp-1.9.6", "beam-dtw-layout-3", result.source, stream, languages.join('+'),
                         QString::fromLatin1(model.sha), result.enhanced, QString::fromLatin1(detector.sha), tuning});
    }
};

LocalTranscription::LocalTranscription(TranscriptionModels &catalog, const PlaybackRecord &record, Attach attach,
                                       QString helper, QString cache)
    : models(catalog), record(&record), attach(std::move(attach)),
      helper(helper.isEmpty() ? WhisperProtocol::executable() : helper),
      cache(cache.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/Transcriptions" : cache) {
    connect(qApp, &QCoreApplication::aboutToQuit, this, &LocalTranscription::clear);
}

LocalTranscription::~LocalTranscription() { stop(); }

void LocalTranscription::serve(const PlaybackRecord &owned, Attach load) {
    record = &owned;
    attach = std::move(load);
    // The owner before may never say whether it could load them.
    if (job && job->ready) hand();
}

QString LocalTranscription::languageIssue(const QString &model, const QString &language) const {
    const auto *entry = models.find(model);
    if (!entry || !entry->unsupported.contains(language)) return {};
    return tr("%1 doesn’t understand %2. These models do: %3.").arg(entry->name, TranscriptionLanguage::name(language),
                                                                    models.supporting(language).join(", "));
}

QVariantList LocalTranscription::languages() const {
    auto codes = TranscriptionLanguage::codes();
    std::sort(codes.begin(), codes.end(), [](const auto &a, const auto &b) {
        return TranscriptionLanguage::name(a) < TranscriptionLanguage::name(b);
    });
    QVariantList result{QVariantMap{{"name", tr("Auto · Multi-language")}, {"code", "auto"}}};
    for (const auto &code : codes)
        result.append(QVariantMap{{"name", TranscriptionLanguage::name(code)}, {"code", code}});
    return result;
}

void LocalTranscription::setSource(const QString &video, bool hasVideo, double duration, const QVariantList &tracks,
                                   double start) {
    QVariantMap selected;
    for (const auto &track : tracks) {
        const auto fields = track.toMap();
        if (!fields.value("selected").toBool()) continue;
        if (!selected.isEmpty()) { selected.clear(); break; }
        selected = fields;
    }
    const auto path = hasVideo ? video : QString();
    if (media == path && audio == selected && duration == seconds && start == origin) return;
    if (!samePath(media, path) || audio.value("trackId") != selected.value("trackId") ||
        audio.value("stream") != selected.value("stream") || audio.value("external") != selected.value("external")) {
        last = {};
        stop();
    }
    audio = selected;
    media = path;
    seconds = duration;
    origin = start;
    emit changed();
}

QString LocalTranscription::unavailable() const {
    if (media.isEmpty()) return tr("Open a local video to generate subtitles.");
    if (audio.isEmpty()) return tr("Select an audio track with speech first.");
    if (audio.value("stream", -1).toInt() < 0) return tr("Can’t identify this audio stream. Select another track.");
    return {};
}

bool LocalTranscription::fits(double seconds, qint64 free) {
    return free < 0 || free >= seconds * samplesPerSecond * 2 + 1048576;
}

void LocalTranscription::clear() {
    last = {};
    media.clear();
    audio.clear();
    stop();
}

QString LocalTranscription::status() const {
    return message;
}

double LocalTranscription::progress() const {
    return fraction;
}

void LocalTranscription::cancel() { stop(); }

void LocalTranscription::subtitleChosen() {
    if (job) job->select = false;
}

void LocalTranscription::stop(const QString &reason) {
    asking.drop();
    auto retired = std::move(job);
    MediaExtraction::stop(child, retired ? std::move(retired->stage) : nullptr);
    if (retired) models.setInUse({}, false);
    message.clear();
    failure = reason;
    fraction = -1;
    others = false;
    emit changed();
}

void LocalTranscription::check(const std::function<void()> &next) {
    asking.ask([media = media, result = job->result, model = job->model, detector = job->detector] {
        return result.current(media) && model.current() && (!result.enhanced || detector.current());
    }, [this, next](bool same) {
        if (same) next();
        else stop(tr("The video, audio or model changed. Try again."));
    });
}

void LocalTranscription::start(const QString &id, bool enhanced, const QString &language, bool select, bool certain) {
    if (busy()) return;
    undecided = false;
    if (!available()) { stop(unavailable()); return; }
    if (language != "auto" && !TranscriptionLanguage::codes().contains(language)) {
        stop(tr("Choose the spoken language."));
        return;
    }
    const auto issue = languageIssue(id, language);
    if (!issue.isEmpty()) { stop(issue); return; }
    if (models.busy()) { stop(tr("Wait for the model to finish preparing.")); return; }
    const auto missing = models.missing(id, enhanced);
    if (id == models.detector() || missing.isEmpty() || missing.value("bytes").toLongLong() > 0) {
        stop(tr("Download or link the required models in Settings."));
        return;
    }
    auto next = std::make_unique<Job>();
    next->modelId = id;
    next->result.externalAudio = audio.value("external").toString();
    next->result.enhanced = enhanced;
    next->source = next->result.externalAudio.isEmpty() ? media : next->result.externalAudio;
    next->stream = audio.value("stream").toInt();
    next->language = language;
    next->select = select;
    next->several = !certain || language == "auto";
    last = {};
    job = std::move(next);
    failure.clear();
    message = tr("Preparing audio…");
    asking.ask([media = media, audio = job->result.externalAudio] { return GeneratedSubtitle::fingerprint(media, audio); },
               [this](const QString &source) {
        if (source.isEmpty()) { stop(tr("Can’t read this video or audio track.")); return; }
        job->result.source = source;
        prepare();
    });
    if (asking.waiting()) emit changed();
}

void LocalTranscription::prepare() {
    job->model = models.resolve(job->modelId);
    job->tuning = models.find(job->modelId)->tuning;
    if (job->result.enhanced) job->detector = models.resolve(models.detector());
    check([this] {
        models.setInUse(job->modelId, job->result.enhanced);
        reuse();
    });
}

void LocalTranscription::extract(bool difference) {
    if (!std::isfinite(seconds) || seconds <= 0 || seconds * samplesPerSecond > maxSamples) {
        stop(tr("This video has an unknown duration or is too long to transcribe."));
        return;
    }
    if (!difference) job->stage = std::make_unique<JobFolder>(QDir::tempPath() + "/player-speech-XXXXXX");
    if (!job->stage->isValid()) { stop(tr("Can’t create a temporary folder for the audio.")); return; }
    const QStorageInfo storage(job->stage->path());
    if (storage.isValid() && !fits(seconds, storage.bytesAvailable())) {
        stop(tr("Free disk space for the temporary audio and try again."));
        return;
    }
    message = tr("Preparing audio…");
    fraction = -1;
    auto *ffmpeg = child = new MediaProcess(this);
    ffmpeg->setWorkingDirectory(job->stage->path());
    ffmpeg->setStandardErrorFile(job->stage->filePath("ffmpeg.log"));
    ffmpeg->setStandardOutputFile(MediaProcess::nullDevice());
    connect(ffmpeg, &MediaProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) stop(tr("Couldn’t start FFmpeg. Check the Player installation."));
    });
    const QString output = difference ? "difference.pcm" : "audio.pcm";
    connect(ffmpeg, &MediaProcess::finished, this, [this, ffmpeg, difference, output](int code, QProcess::ExitStatus status) {
        child = nullptr;
        ffmpeg->deleteLater();
        check([=] {
            const auto size = QFileInfo(job->stage->filePath(output)).size();
            QFile log(job->stage->filePath("ffmpeg.log"));
            if (log.open(QFile::ReadOnly)) log.seek(qMax<qint64>(0, log.size() - 65536));
            const bool unread = log.readAll().contains("Error during demuxing");
            log.close(); // Windows can't remove the folder while it's open.
            if (status != QProcess::NormalExit || code || unread || size < 2 || size % 2 || size > 2 * maxSamples) {
                stop(tr("Couldn’t prepare this audio track. Check the source and available disk space."));
                return;
            }
            QFile mono(job->stage->filePath("audio.pcm")), other(job->stage->filePath("difference.pcm"));
            // Sound that is inverted in one channel is only in the difference.
            if (!difference && mono.open(QFile::ReadOnly) && MediaExtraction::faint(mono)) {
                mono.close();
                extract(true);
                return;
            }
            if (difference) {
                const bool inverted = mono.open(QFile::ReadOnly) && other.open(QFile::ReadOnly) && MediaExtraction::cancelled(mono, other);
                mono.close();
                other.close();
                if (inverted ? !mono.remove() || !other.rename(mono.fileName()) : !other.remove()) {
                    stop(tr("Couldn’t prepare this audio track. Check the source and available disk space."));
                    return;
                }
            }
            decode();
        });
    });
    // An mpv track id is local to the track type, not an FFmpeg stream index.
    // FFmpeg skips a damaged packet, as playback does, and the filter fills its place.
    // It exits normally when the source can't be read to the end too, and only its log
    // tells that apart from a track that ends early.
    MediaExtraction::start(ffmpeg, "ffmpeg", QStringList{"-nostdin", "-v", "error", "-threads", "2", "-protocol_whitelist", "file"} +
        MediaExtraction::timedAudio({"-i", job->source, "-map", QString("0:%1").arg(job->stream)},
                                    MediaExtraction::origin(audio, origin), samplesPerSecond, 0, seconds,
                                    difference ? MediaExtraction::difference(samplesPerSecond) : QString()) + QStringList{output});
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
            // Separating speakers takes the last quarter of the bar. Other languages leave it less.
            const bool speakers = event.speakers >= 0;
            const double left = event.parts >= 0 ? .05 : event.checking >= 0 ? .2 : .25;
            message = speakers ? tr("Separating speakers…") :
                event.parts >= 0 ? tr("Transcribing the %1 parts…").arg(TranscriptionLanguage::name(event.part)) :
                event.checking >= 0 ? tr("Checking the languages…") :
                job->result.enhanced ? tr("Transcribing · Pass %1 of 2").arg(event.pass) : tr("Transcribing…");
            others = event.parts >= 0;
            // Speakers are separated once more if the parts in other languages didn't work out.
            fraction = std::max(fraction, speakers ? 1 - left + left * event.speakers / 100 :
                others ? onceHeard + .15 * event.parts / 100 :
                event.checking >= 0 ? .75 + .05 * event.checking / 100 : .75 * event.progress(job->result.enhanced));
        } else if (job->language == "auto") message = tr("Identifying the spoken language…");
        emit changed();
    });
    connect(process, &WhisperProcess::complete, this, [this, process](const QString &error) {
        child = nullptr;
        process->deleteLater();
        const auto result = process->events;
        const auto issue = error == "unsupported-language" ? languageIssue(job->modelId, result.language) : QString();
        undecided = error == "language";
        if (process->retryOnCpu(error)) {
            // Nothing of the failed attempt carries over: its files, the bar and the time left.
            for (const auto name : {"result.srt", "languages.json"}) QFile::remove(job->stage->filePath(name));
            fraction = -1;
            others = false;
            emit retried(process->seconds());
            decode();
            return;
        }
        if (!error.isEmpty()) { stop(issue.isEmpty() ? helperFailure(error, result.language) : issue); return; }
        check([this, result] {
            if (result.family != models.find(job->modelId)->family || !TranscriptionLanguage::codes().contains(result.language) ||
                (!job->several && result.language != job->language)) {
                stop(tr("The transcription result didn’t match the request. Try again."));
                return;
            }
            job->result.warning = result.warning;
            finish(result.language, result.others);
        });
    });
    process->run(helper, {{"action", "transcribe"}, {"model", job->model.path},
        {"digest", QString::fromLatin1(job->model.sha)}, {"language", job->language}, {"several", job->several}, {"enhanced", job->result.enhanced},
        {"tuning", job->tuning}, {"detector", job->detector.path}, {"detectorDigest", QString::fromLatin1(job->detector.sha)}});
    emit changed();
}

void LocalTranscription::reuse() {
    const auto entries = record->generatedSubtitles();
    QStringList languages{job->language};
    if (job->several) {
        // Results without this are from before Player looked for other languages, or someone chose the language.
        job->result.detection = checksum({"parts-1", job->result.source, job->stream, QString::fromLatin1(job->model.sha)});
        const auto heard = std::find_if(entries.begin(), entries.end(), [this](const GeneratedSubtitle &entry) {
            return entry.detection == job->result.detection && TranscriptionLanguage::codes().contains(entry.language);
        });
        if (heard == entries.end()) return extract();
        languages = heard->languages();
        job->language = heard->language;
    }
    const auto known = entries.value(job->recipe(languages));
    if (known.languages() != languages) return extract();
    asking.ask([known, media = media, length = qRound(seconds * 1000)] {
        auto entry = known;
        if (!entry.current(media)) return GeneratedSubtitle();
        auto bytes = entry.read(entry.path);
        if (bytes.isEmpty() && entry.path != entry.cache) {
            entry.path = entry.cache;
            bytes = entry.read(entry.path);
        }
        return TranscriptionCues::valid(bytes, length) ? entry : GeneratedSubtitle();
    }, [this](GeneratedSubtitle entry) {
        if (entry.id.isEmpty()) return extract();
        if (!job->result.detection.isEmpty()) entry.detection = job->result.detection;
        publish(entry);
    });
}

void LocalTranscription::finish(const QString &language, const QStringList &others) {
    QFile file(job->stage->filePath("result.srt"));
    if (!file.open(QFile::ReadOnly)) { stop(helperFailure("invalid", {})); return; }
    const auto bytes = file.read(TranscriptionCues::maxBytes + 1);
    file.close();
    if (!TranscriptionCues::valid(bytes, qRound(seconds * 1000))) {
        stop(helperFailure("invalid", {}));
        return;
    }
    auto result = job->result;
    result.language = language;
    if (QFile parts(job->stage->filePath("languages.json")); job->several && parts.open(QFile::ReadOnly))
        result.parts = GeneratedSubtitle::unpack(QJsonDocument::fromJson(parts.readAll()).array());
    // Only name what's really in there.
    for (const auto &other : others) if (result.languages().mid(1).contains(other)) result.others << other;
    result.id = job->recipe(result.languages());
    result.sha = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    auto path = QDir(cache).filePath(result.id + ".srt");
    const auto save = [&] { return FinishedFiles::replace(path, bytes) == FinishedFiles::Outcome::Done; };
    bool saved = !QFileInfo(path).isSymLink() && QDir().mkpath(cache) && save();
    if (!saved) {
        // On Windows an earlier result that is open in another program keeps its name.
        path = QDir(cache).filePath(result.id + '-' + QUuid::createUuid().toString(QUuid::Id128) + ".srt");
        saved = save();
    }
    if (!saved) {
        stop(tr("Couldn’t cache subtitles. Check the disk and source, then try again."));
        return;
    }
    result.cache = result.path = QFileInfo(path).canonicalFilePath();
    publish(result);
}

void LocalTranscription::publish(const GeneratedSubtitle &result) {
    check([this, result] {
        job->ready = result;
        hand();
    });
}

void LocalTranscription::hand() {
    const auto result = *job->ready;
    attach(result, job->select, asking.expect([this, result](bool attached) {
        if (!attached) { stop(tr("Couldn’t load the generated subtitles. Try again.")); return; }
        last = result;
        stop();
        if (last.warning) {
            message = tr("Some repeated lines couldn’t be checked and were kept.");
            emit changed();
        }
        emit generated();
    }));
}

void LocalTranscription::show() {
    if (!last.path.isEmpty()) attach(last, true, [](bool) {});
}

void LocalTranscription::saveBeside() {
    saveTo(QUrl::fromLocalFile(QFileInfo(media).absolutePath()));
}

void LocalTranscription::saveTo(const QUrl &folder) {
    if (busy() || asking.waiting() || last.path.isEmpty() || saved()) return;
    asking.ask([track = last, media = media, folder = folder.toLocalFile()] { return track.copyTo(folder, media); },
               [this](const std::optional<GeneratedSubtitle> &copy) {
        if (!copy) failure = tr("The source or subtitles changed. Generate subtitles again.");
        else if (copy->path.isEmpty()) failure = tr("Couldn’t save a copy. Choose a writable folder and retry.");
        else return attach(*copy, false, asking.expect([this, copy](bool attached) {
            if (attached) {
                last = *copy;
                failure.clear();
            } else failure = tr("The copy was saved, but Player couldn’t switch to it. The cached track is still available.");
            emit changed();
        }));
        emit changed();
    });
}
