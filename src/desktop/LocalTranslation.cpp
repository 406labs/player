#include "LocalTranslation.h"
#include "JobFolder.h"
#include "SubtitleSource.h"
#include "SubtitleLanguage.h"
#include "TranscriptionLanguage.h"
#include "TranslationCues.h"
#include "WhisperProcess.h"
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>
#include <utility>

namespace {
using SubtitleLanguage::translationCodes;
using TranscriptionLanguage::name;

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
    // The other languages it's translated from, the most lines first.
    QStringList others;
    TranscriptionModels::File model;
    bool select = true, certain = false;
    TranslationCues cues;
    std::unique_ptr<JobFolder> stage;
    // On its way to the owner.
    std::optional<GeneratedSubtitle> ready;
};

LocalTranslation::LocalTranslation(TranscriptionModels &catalog, const PlaybackRecord &record, Attach attach,
                                   QString helper, QString cache, Detector detector)
    : models(catalog), record(&record), attach(std::move(attach)),
      helper(helper.isEmpty() ? WhisperProtocol::executable("player-translate") : helper),
      cache(cache.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/Translations" : cache),
      find(std::move(detector)) {
    connect(qApp, &QCoreApplication::aboutToQuit, this, &LocalTranslation::clear);
}

LocalTranslation::~LocalTranslation() { stop(); }

void LocalTranslation::serve(const PlaybackRecord &owned, Attach load) {
    record = &owned;
    attach = std::move(load);
    // The owner before may never say whether it could load them.
    if (job && job->ready) hand();
}

void LocalTranslation::setSource(const QString &video, const QVariantList &tracks) {
    const auto next = MediaExtraction::selectedTrack(tracks);
    if (video == media && selected == next) return;
    if (!samePath(media, video)) clear();
    if (job && next.value("key") != selected.value("key")) job->select = false;
    if (!job && selected.value("key") != next.value("key")) {
        failure.clear();
        // A cached translation can still be exported after reopening a video.
        if (next.contains("translationId")) {
            last = record->generatedSubtitles().value(next.value("translationId").toString());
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
    written.clear();
    ask = false;
    last = {};
    stop();
}

bool LocalTranslation::textual(const QVariantMap &track) {
    static const auto text = QStringLiteral(
        "subrip srt ass ssa webvtt vtt mov_text text microdvd mpl2 jacosub realtext sami subviewer subviewer1 "
        "vplayer pjs stl ssa_text eia_608").split(' ');
    auto codec = track.value("codec").toString().toLower();
    if (codec.isEmpty()) codec = QFileInfo(track.value("external").toString()).suffix().toLower();
    return text.contains(codec);
}

QString LocalTranslation::issue(const QString &video, const QVariantMap &track) {
    if (track.isEmpty() || video.isEmpty()) return tr("Select a text subtitle track first.");
    if (!textual(track)) return tr("Choose text subtitles. Image subtitles can’t be translated.");
    if (track.value("key").toString().isEmpty() || MediaExtraction::input(video, track, false).isEmpty())
        return tr("Player can’t read this subtitle track. Choose another track.");
    return {};
}

QVariantList LocalTranslation::languages() const {
    QVariantList result;
    for (const auto &code : translationCodes())
        result.append(QVariantMap{{"code", code}, {"name", TranscriptionLanguage::name(code)}});
    return result;
}

QString LocalTranslation::status() const {
    if (!job && last.warning) return tr("Some lines couldn’t be translated and kept their original text.");
    return message;
}

double LocalTranslation::progress() const {
    return process ? process->events.progress(false) : -1;
}

void LocalTranslation::cancel() { stop(); }

void LocalTranslation::stop(const QString &reason) {
    asking.drop();
    auto retired = std::move(job);
    MediaExtraction::stop(extractor);
    MediaExtraction::stop(process, retired ? std::move(retired->stage) : nullptr);
    if (retired) models.setInUse({}, false);
    message.clear();
    failure = reason;
    emit changed();
}

void LocalTranslation::start(const QVariantMap &track, const QString &from, const QString &to, bool select, bool certain) {
    if (busy()) return;
    written.clear();
    ask = false;
    if (const auto reason = issue(media, track); !reason.isEmpty()) { stop(reason); return; }
    if (!translationCodes().contains(to) || (from != "auto" && !translationCodes().contains(from)) ||
        (from == to && !track.contains("mixed"))) {
        stop(tr("Choose a different target language."));
        return;
    }
    if (models.busy()) { stop(tr("Wait for the model to finish preparing.")); return; }
    const auto id = models.preferred();
    if (models.resolve(id).path.isEmpty()) { stop(tr("Download or link a translation model first.")); return; }
    job = std::make_unique<Job>();
    job->track = track;
    job->select = select;
    job->certain = certain;
    job->from = from;
    job->to = to;
    job->modelId = id;
    failure.clear();
    message = tr("Reading subtitles…");
    last = {};
    asking.ask([media = media, external = track.value("external").toString()] { return GeneratedSubtitle::fingerprint(media, external); },
               [this](const QString &source) {
        if (source.isEmpty()) { stop(tr("The selected subtitle file is unavailable.")); return; }
        job->fingerprint = source;
        prepare();
    });
    if (asking.waiting()) emit changed();
}

void LocalTranslation::prepare() {
    job->model = models.resolve(job->modelId);
    if (!job->model.current()) { stop(helperError("changed")); return; }
    models.setInUse(job->modelId, false);
    const auto args = MediaExtraction::input(media, job->track, false);
    if (args.isEmpty()) { stop(tr("The selected subtitle track is unavailable.")); return; }
    SubtitleSource::extract(this, extractor, args, job->track,
                            [this](const QByteArray &srt, const QByteArray &) { translate(srt); });
    emit changed();
}

bool LocalTranslation::identify() {
    // Player wrote down who speaks what when it transcribed several languages.
    for (const auto &made : record->generatedSubtitles()) {
        if (made.parts.isEmpty() || QFileInfo(made.path) != QFileInfo(job->track.value("external").toString())) continue;
        QList<bool> kept;
        QMap<QString, int> lines;
        for (const auto &cue : job->cues.times()) {
            const auto language = made.languageAt(qRound(cue.start * 1000), qRound(cue.end * 1000));
            kept << (language == job->to);
            if (!kept.last()) ++lines[language];
        }
        if (lines.isEmpty()) { stop(tr("These subtitles are already in %1.").arg(name(job->to))); return false; }
        job->cues.keep(kept);
        auto sources = made.languages();
        sources.removeIf([&](const QString &code) { return !lines.contains(code); });
        std::stable_sort(sources.begin(), sources.end(), [&](const auto &a, const auto &b) { return lines[a] > lines[b]; });
        job->from = sources.takeFirst();
        // A language in only a few lines isn't worth a mention, as in the name of a transcript.
        sources.removeIf([&](const QString &code) { return lines[code] * 20 < kept.count(false); });
        job->others = sources;
        return true;
    }
    const auto *detector = this->detector();
    if (!detector) return true;
    const auto lines = job->cues.lines();
    if (!job->certain) {
        written = detector->detect(lines);
        const auto label = TranscriptionLanguage::tag(job->track.value("lang").toString());
        if (label.isEmpty() ? written.isEmpty() : !written.isEmpty() && written != label && detector->languages().contains(label)) {
            // Either of them can be wrong. The detector has no say about languages it doesn't know.
            ask = true;
            stop(label.isEmpty() ? tr("Player couldn’t tell which language these subtitles are in. Choose it and try again.")
                                 : tr("These subtitles are labeled %1, but they look like %2. Choose the language and try again.").arg(name(label), name(written)));
            return false;
        }
        if (label.isEmpty()) job->from = translationCodes().contains(written) ? written : QStringLiteral("auto");
        if (written == job->to) {
            stop(tr("These subtitles are already in %1.").arg(name(job->to)));
            return false;
        }
    }
    // Films can have scenes in the wanted language already.
    QList<bool> kept;
    for (const auto &language : detector->each(lines)) kept << (language == job->to);
    // Someone who says that these are in another language knows better.
    if (kept.count(true) * 2 <= kept.size()) job->cues.keep(kept);
    return true;
}

void LocalTranslation::translate(const QByteArray &source) {
    if (!job->cues.read(source)) { stop(tr("No readable subtitle text. Choose a different track.")); return; }
    if (!identify()) return;
    job->stage = std::make_unique<JobFolder>(QDir::tempPath() + "/player-translate-XXXXXX");
    const auto data = job->cues.request();
    QFile input(job->stage->filePath("source.json"));
    if (data.size() > 10000000) { stop(tr("This subtitle track is too large to translate.")); return; }
    if (!job->stage->isValid() || !input.open(QFile::WriteOnly | QFile::NewOnly) ||
        input.write(data) != data.size() || !input.flush()) {
        stop(helperError("write"));
        return;
    }
    input.close();
    run(input.fileName());
}

void LocalTranslation::run(const QString &input) {
    message = tr("Loading translation model…");
    const auto &model = *models.find(job->modelId);
    process = new WhisperProcess(this);
    connect(process, &WhisperProcess::updated, this, [this] {
        if (!process->events.family.isEmpty())
            message = tr("Translating to %1…").arg(TranscriptionLanguage::name(job->to));
        emit changed();
    });
    connect(process, &WhisperProcess::complete, this, [this, input, family = model.family](const QString &reason) {
        if (process->retryOnCpu(reason)) {
            emit retried(process->seconds());
            std::exchange(process, nullptr)->deleteLater();
            QFile::remove(job->stage->filePath("result.json"));
            run(input);
            return;
        }
        if (!reason.isEmpty()) stop(helperError(reason));
        else if (process->events.family != family || process->events.digest != job->model.sha) stop(helperError("changed"));
        else finish();
    });
    // With several languages, or one it isn't made for, the model has to see for itself.
    const auto from = translationCodes().contains(job->from) && job->others.isEmpty() ? name(job->from) : QString();
    process->run(helper, {{"action", "translate"}, {"model", job->model.path}, {"family", model.family},
                          {"digest", QString::fromLatin1(job->model.sha)}, {"bytes", model.bytes},
                          {"tuning", model.tuning}, {"from", from},
                          {"to", TranscriptionLanguage::name(job->to)}, {"source", input},
                          {"destination", job->stage->filePath("result.json")}});
    emit changed();
}

void LocalTranslation::finish() {
    asking.ask([media = media, external = job->track.value("external").toString(), wanted = job->fingerprint, model = job->model] {
        const bool same = model.current() && wanted == GeneratedSubtitle::fingerprint(media, external);
        return same ? GeneratedSubtitle::fingerprint(media, {}) : QString();
    }, [this](const QString &source) {
        if (source.isEmpty()) stop(tr("The video, subtitle file or model changed. Try again."));
        else publish(source);
    });
}

void LocalTranslation::publish(const QString &source) {
    QFile output(job->stage->filePath("result.json"));
    if (!output.open(QFile::ReadOnly) || output.size() > 10000000) { stop(helperError("decode")); return; }
    const auto reply = output.readAll();
    output.close();
    // Apply the original track's latest corrections once. The new SRT has
    // its own track key, with no inherited delay, drift or scoped shifts.
    const auto timing = record->subtitleTiming(job->track.value("key").toString());
    const auto bytes = job->cues.render(reply, job->to, timing);
    if (bytes.isEmpty() || bytes.size() > 5000000) { stop(tr("The translated subtitles are invalid. Try again.")); return; }
    GeneratedSubtitle result;
    result.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    result.source = source;
    result.translatedFrom = job->from;
    result.others = job->others;
    result.language = job->to;
    result.warning = process->events.warning;
    result.sha = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    QTemporaryFile file(QDir(cache).filePath("translation-XXXXXX." + result.language + ".srt"));
    if (!QDir().mkpath(cache) || !file.open() || file.fileName().isEmpty() ||
        file.write(bytes) != bytes.size() || !file.flush()) { stop(helperError("write")); return; }
    file.close();
    result.path = result.cache = QFileInfo(file.fileName()).canonicalFilePath();
    file.setAutoRemove(false);
    job->ready = result;
    hand();
}

void LocalTranslation::hand() {
    const auto result = *job->ready;
    attach(result, job->select, asking.expect([this, result](bool attached) {
        if (!attached) {
            QFile::remove(result.cache);
            stop(tr("Couldn’t load the translated subtitles. Try again."));
            return;
        }
        last = result;
        stop();
        emit translated();
    }));
}

void LocalTranslation::saveBeside() {
    saveTo(QUrl::fromLocalFile(QFileInfo(media).absolutePath()));
}

void LocalTranslation::saveTo(const QUrl &folder) {
    if (busy() || asking.waiting() || last.path.isEmpty() || saved() || folder.isEmpty()) return;
    asking.ask([track = last, media = media, folder = folder.toLocalFile()] { return track.copyTo(folder, media); },
               [this](const std::optional<GeneratedSubtitle> &copy) {
        if (!copy) failure = tr("The video or translation changed. Translate the track again.");
        else if (copy->path.isEmpty()) failure = tr("Couldn’t save a copy. Choose a writable folder and retry.");
        else return attach(*copy, false, asking.expect([this, copy](bool attached) {
            if (attached) {
                last = *copy;
                failure.clear();
            } else failure = tr("The copy was saved. The cached translation is still available in Player.");
            emit changed();
        }));
        emit changed();
    });
}
