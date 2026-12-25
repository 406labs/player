#include "LocalTranslation.h"
#include "SubtitleSource.h"
#include "SubtitleLanguage.h"
#include "TrackPreferences.h"
#include "TranscriptionLanguage.h"
#include "TranslationCues.h"
#include "WhisperProcess.h"
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>
#include <utility>

namespace {
using SubtitleLanguage::translationCodes;

QString helperError(const QString &reason) {
    if (reason == "missing")
        return QObject::tr("The translation helper is missing. Reinstall Player and try again.");
    if (reason == "changed" || reason == "model")
        return QObject::tr("Couldn’t load the translation model. Check the file in Settings and retry.");
    if (reason == "decode")
        return QObject::tr("No subtitles could be translated. Check the languages and try again.");
    if (reason == "write") return QObject::tr("Couldn’t write the translation. Check free space and retry.");
    return QObject::tr("Translation stopped unexpectedly. Try again.");
}
}

struct LocalTranslation::Job {
    QVariantMap track;
    QString fingerprint, from, to, modelId;
    TranscriptionModels::File model;
    bool downloading = false, select = true;
    TranslationCues cues;
    std::unique_ptr<QTemporaryDir> stage;
};

LocalTranslation::LocalTranslation(TranscriptionModels &catalog, const PlaybackRecord &record, Attach attach,
                                   QString helper, QString cache)
    : models(catalog), record(record), attach(std::move(attach)),
      helper(helper.isEmpty() ? WhisperProtocol::executable("player-translate") : helper),
      cache(cache.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/Translations" : cache) {
    connect(qApp, &QCoreApplication::aboutToQuit, this, &LocalTranslation::clear);
    connect(&models, &TranscriptionModels::transferred, this, [this] {
        if (job && job->downloading) emit changed();
    });
    connect(&models, &TranscriptionModels::changed, this, [this] {
        if (!job || !job->downloading || models.busy()) return;
        job->downloading = false;
        if (!models.error().isEmpty() || models.resolve(job->modelId).path.isEmpty()) stop(models.error());
        else prepare();
    });
}

LocalTranslation::~LocalTranslation() { stop(); }

void LocalTranslation::setSource(const QString &video, const QVariantList &tracks) {
    const auto next = MediaExtraction::selectedTrack(tracks);
    if (video == media && selected == next) return;
    if (media != video) clear();
    if (job && next.value("key") != job->track.value("key")) job->select = false;
    if (!job && selected.value("key") != next.value("key")) {
        failure.clear();
        // A cached translation can still be exported after reopening a video.
        if (next.contains("translationId")) {
            last = record.generatedSubtitles().value(next.value("translationId").toString());
        }
    }
    media = video;
    selected = next;
    emit changed();
}

void LocalTranslation::subtitleChosen() {
    if (job) job->select = false;
}

void LocalTranslation::clear() {
    media.clear();
    selected.clear();
    last = {};
    stop();
}

QString LocalTranslation::unavailable() const {
    if (selected.isEmpty() || !QFileInfo(media).isFile()) return tr("Select a text subtitle track first.");
    static const auto text = QStringLiteral(
        "subrip srt ass ssa webvtt vtt mov_text text microdvd mpl2 jacosub realtext sami subviewer subviewer1 "
        "vplayer pjs stl ssa_text eia_608").split(' ');
    auto codec = selected.value("codec").toString().toLower();
    if (codec.isEmpty()) codec = QFileInfo(selected.value("external").toString()).suffix().toLower();
    if (!text.contains(codec)) return tr("Choose text subtitles. Image subtitles can’t be translated.");
    if (selected.value("key").toString().isEmpty() || MediaExtraction::input(media, selected, false).isEmpty())
        return tr("Player can’t read this subtitle track. Choose another track.");
    return {};
}

QString LocalTranslation::track() const {
    return (job ? job->track : selected).value("label").toString();
}

QString LocalTranslation::sourceLanguage() const {
    if (job) return job->from;
    const auto code = TranscriptionLanguage::tag(selected.value("lang").toString());
    return translationCodes().contains(code) ? code : QStringLiteral("auto");
}

QString LocalTranslation::preferredTarget() const {
    if (job) return job->to;
    QSettings settings;
    const auto preferred = TranscriptionLanguage::tag(TrackPreferences::defaultSubtitleLanguage());
    const QStringList choices{preferred, settings.value("translation/target").toString(),
                              TranscriptionLanguage::tag(QLocale::system().name()), "en", "es"};
    const auto from = sourceLanguage();
    for (const auto &choice : choices)
        if (choice != from && translationCodes().contains(choice)) return choice;
    return "es";
}

QVariantList LocalTranslation::languages() const {
    QVariantList result;
    for (const auto &code : translationCodes())
        result.append(QVariantMap{{"code", code}, {"name", TranscriptionLanguage::name(code)}});
    return result;
}

QString LocalTranslation::status() const {
    if (job && job->downloading) return models.status();
    if (!job && last.warning) return tr("Some lines couldn’t be translated and kept their original text.");
    return message;
}

double LocalTranslation::progress() const {
    if (job && job->downloading) return models.progress();
    return process ? process->events.progress(false) : -1;
}

void LocalTranslation::cancel() { stop(); }

void LocalTranslation::stop(const QString &reason) {
    auto retired = std::move(job);
    MediaExtraction::stop(extractor);
    WhisperProtocol::reap(std::exchange(process, nullptr), this);
    if (retired && retired->downloading) models.cancel();
    else if (retired) models.setInUse({}, false);
    message.clear();
    failure = reason;
    emit changed();
}

void LocalTranslation::start(const QString &from, const QString &to, bool download) {
    if (busy()) return;
    if (!available()) { stop(unavailable()); return; }
    if (!translationCodes().contains(to) || (from != "auto" && !translationCodes().contains(from)) || from == to) {
        stop(tr("Choose a different target language."));
        return;
    }
    if (models.busy()) { stop(tr("Wait for the model to finish preparing.")); return; }
    const auto id = models.preferred();
    const bool missing = models.resolve(id).path.isEmpty();
    if (missing && !download) { stop(tr("Download or link a translation model first.")); return; }
    const auto source = GeneratedSubtitle::fingerprint(media, selected.value("external").toString());
    if (source.isEmpty()) { stop(tr("The selected subtitle file is unavailable.")); return; }
    QSettings().setValue("translation/target", to);
    job = std::make_unique<Job>();
    job->track = selected;
    job->fingerprint = source;
    job->from = from;
    job->to = to;
    job->modelId = id;
    failure.clear();
    message.clear();
    last = {};
    if (missing) {
        job->downloading = true;
        models.download(id, false);
        emit changed();
    } else prepare();
}

void LocalTranslation::prepare() {
    job->model = models.resolve(job->modelId);
    if (!job->model.current()) { stop(helperError("changed")); return; }
    models.setInUse(job->modelId, false);
    const auto args = MediaExtraction::input(media, job->track, false);
    if (args.isEmpty()) { stop(tr("The selected subtitle track is unavailable.")); return; }
    message = tr("Reading subtitles…");
    SubtitleSource::extract(this, extractor, args, job->track,
                            [this](const QByteArray &srt, const QByteArray &) { translate(srt); });
    emit changed();
}

void LocalTranslation::translate(const QByteArray &source) {
    if (!job->cues.read(source)) { stop(tr("No readable subtitle text. Choose a different track.")); return; }
    job->stage = std::make_unique<QTemporaryDir>(QDir::tempPath() + "/player-translate-XXXXXX");
    const auto data = job->cues.request();
    QFile input(job->stage->filePath("source.json"));
    if (data.size() > 10000000) { stop(tr("This subtitle track is too large to translate.")); return; }
    if (!job->stage->isValid() || !input.open(QFile::WriteOnly | QFile::NewOnly) ||
        input.write(data) != data.size() || !input.flush()) {
        stop(helperError("write"));
        return;
    }
    input.close();
    message = tr("Loading translation model…");
    const auto &model = *models.find(job->modelId);
    process = new WhisperProcess(this);
    connect(process, &WhisperProcess::updated, this, [this] {
        if (!process->events.family.isEmpty())
            message = tr("Translating to %1…").arg(TranscriptionLanguage::name(job->to));
        emit changed();
    });
    connect(process, &WhisperProcess::complete, this, [this, family = model.family](const QString &reason) {
        if (!reason.isEmpty()) stop(helperError(reason));
        else if (process->events.family != family || process->events.digest != job->model.sha) stop(helperError("changed"));
        else finish();
    });
    const auto from = job->from == "auto" ? QString() : TranscriptionLanguage::name(job->from);
    process->run(helper, {{"action", "translate"}, {"model", job->model.path}, {"family", model.family},
                          {"digest", QString::fromLatin1(job->model.sha)}, {"bytes", model.bytes},
                          {"tuning", model.tuning}, {"from", from},
                          {"to", TranscriptionLanguage::name(job->to)}, {"source", input.fileName()},
                          {"destination", job->stage->filePath("result.json")}});
    emit changed();
}

void LocalTranslation::finish() {
    if (!job->model.current() ||
        job->fingerprint != GeneratedSubtitle::fingerprint(media, job->track.value("external").toString())) {
        stop(tr("The video, subtitle file or model changed. Try again."));
        return;
    }
    QFile output(job->stage->filePath("result.json"));
    if (!output.open(QFile::ReadOnly) || output.size() > 10000000) { stop(helperError("decode")); return; }
    const auto reply = output.readAll();
    output.close();
    // Apply the original track's latest corrections once. The new SRT has
    // its own track key, with no inherited delay, drift or scoped shifts.
    const auto timing = record.subtitleTiming(job->track.value("key").toString());
    const auto bytes = job->cues.render(reply, job->to, timing);
    if (bytes.isEmpty() || bytes.size() > 5000000) { stop(tr("The translated subtitles are invalid. Try again.")); return; }
    GeneratedSubtitle result;
    result.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    result.source = GeneratedSubtitle::fingerprint(media, {});
    result.translatedFrom = job->from;
    result.language = job->to;
    result.warning = process->events.warning;
    result.sha = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    QTemporaryFile file(QDir(cache).filePath("translation-XXXXXX." + result.language + ".srt"));
    if (!QDir().mkpath(cache) || !file.open() || file.fileName().isEmpty() ||
        file.write(bytes) != bytes.size() || !file.flush()) { stop(helperError("write")); return; }
    file.close();
    result.path = result.cache = QFileInfo(file.fileName()).canonicalFilePath();
    if (!attach(result, job->select)) { stop(tr("Couldn’t load the translated subtitles. Try again.")); return; }
    file.setAutoRemove(false);
    last = std::move(result);
    stop();
    emit translated();
}

QString LocalTranslation::resultTitle() const {
    return last.path.isEmpty() ? QString() : tr("Translated · %1").arg(TranscriptionLanguage::name(last.language));
}

void LocalTranslation::saveBeside() {
    saveTo(QUrl::fromLocalFile(QFileInfo(media).absolutePath()));
}

void LocalTranslation::saveTo(const QUrl &folder) {
    if (busy() || last.path.isEmpty() || saved() || folder.isEmpty()) return;
    const auto bytes = last.read(last.cache);
    if (!last.current(media) || bytes.isEmpty()) {
        failure = tr("The video or translation changed. Translate the track again.");
    } else {
        auto copy = last;
        copy.path = folder.isLocalFile() ? last.writeCopy(folder.toLocalFile(), media, bytes) : QString();
        if (copy.path.isEmpty()) failure = tr("Couldn’t save a copy. Choose a writable folder and retry.");
        else if (!copy.current(media) || !attach(copy, false))
            failure = tr("The copy was saved. The cached translation is still available in Player.");
        else {
            last = std::move(copy);
            failure.clear();
        }
    }
    emit changed();
}
