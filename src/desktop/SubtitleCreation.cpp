#include "SubtitleCreation.h"
#include "SubtitleLanguage.h"
#include "SubtitleSource.h"
#include "SystemMemory.h"
#include "TrackPreferences.h"
#include "TranscriptionLanguage.h"
#include "TranslationCues.h"
#include "MediaExtraction.h"
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <cmath>
#include <utility>

namespace {
using TranscriptionLanguage::name;

QString languageOf(const QVariantMap &track) {
    return TranscriptionLanguage::tag(track.value("lang").toString());
}

// Nobody knows the language when the text doesn't match its label.
QString knownLanguage(const QVariantMap &track) {
    return track.contains("disputed") ? QString() : languageOf(track);
}

QString sizeLabel(qint64 bytes) {
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeSIFormat);
}

// Signs and songs leave out the dialogue.
bool partial(const QVariantMap &track) {
    static const QRegularExpression words(R"(\b(forced|signs|songs)\b)", QRegularExpression::CaseInsensitiveOption);
    return track.value("forced").toBool() || track.value("title").toString().contains(words);
}

// What the track is and where it comes from. The exact name is for telling similar ones apart.
QString trackName(const QVariantMap &track, const QString &video, bool exact = false) {
    auto title = track.value("title").toString();
    if (track.value("generated").toBool()) return title;
    // A language that Player worked out is next to the question about it.
    const auto code = track.contains("unlabeled") ? QString() : knownLanguage(track);
    const auto external = track.value("external").toString();
    auto text = code.isEmpty() ? SubtitleCreation::tr("Subtitles") : SubtitleCreation::tr("%1 subtitles").arg(name(code));
    // The title of a file is what's left of its name.
    if (!external.isEmpty() && !partial(track)) title.clear();
    if (title.isEmpty() && track.value("forced").toBool()) title = SubtitleCreation::tr("Forced");
    if (!title.isEmpty() && title.compare(name(languageOf(track)), Qt::CaseInsensitive) != 0) text += QStringLiteral(" · ") + title;
    if (external.isEmpty())
        return exact ? SubtitleCreation::tr("%1 (track %2 in the video)").arg(text).arg(track.value("trackId").toInt())
                     : SubtitleCreation::tr("%1 (in the video)").arg(text);
    const QFileInfo file(external);
    if (exact) return QStringLiteral("%1 (%2)").arg(text, file.fileName());
    return (file.absolutePath() == QFileInfo(video).absolutePath() ? SubtitleCreation::tr("%1 (file next to the video)")
                                                                   : SubtitleCreation::tr("%1 (file in another folder)")).arg(text);
}

// The file, if it's one that someone can find.
QString fileName(const QVariantMap &track) {
    return track.value("generated").toBool() ? QString() : QFileInfo(track.value("external").toString()).fileName();
}
}

const QString SubtitleCreation::audioSource = QStringLiteral("audio");

SubtitleCreation::SubtitleCreation(LocalTranscription &transcription, LocalTranslation &translation,
                                   TranscriptionModels &speech, TranscriptionModels &translators, Memory memory,
                                   SubtitleTurn *turn)
    : transcription(transcription), translation(translation), speech(speech), translators(translators),
      memory(memory ? std::move(memory) : Memory(SystemMemory::available)) {
    setTurn(turn);
    connect(&transcription, &LocalTranscription::changed, this, &SubtitleCreation::check);
    connect(&translation, &LocalTranslation::changed, this, &SubtitleCreation::check);
    connect(&transcription, &LocalTranscription::retried, this, [this](double seconds) { forget(seconds); });
    connect(&translation, &LocalTranslation::retried, this, [this](double seconds) { forget(seconds); });
    for (auto *models : {&speech, &translators}) {
        connect(models, &TranscriptionModels::changed, this, &SubtitleCreation::check);
        connect(models, &TranscriptionModels::transferred, this, &SubtitleCreation::check);
    }
    reset();
}

SubtitleCreation::~SubtitleCreation() { MediaExtraction::stop(reader); }

void SubtitleCreation::setTurn(SubtitleTurn *value) {
    if (turn) turn->disconnect(this);
    turn = value;
    if (turn) connect(turn, &SubtitleTurn::freed, this, &SubtitleCreation::check);
}

QVariantMap SubtitleCreation::unlabeled() const {
    for (const auto &entry : subtitles) {
        const auto fields = entry.toMap();
        if (languageOf(fields).isEmpty() && !written.contains(fields.value("key").toString()) && !partial(fields) &&
            LocalTranslation::issue(media, fields).isEmpty()) return fields;
    }
    return {};
}

bool SubtitleCreation::identify() {
    if (reader) return true;
    if (job || !translation.detector()) return false;
    const auto fields = unlabeled();
    if (fields.isEmpty()) return false;
    const auto key = fields.value("key").toString();
    SubtitleSource::extract(this, reader, MediaExtraction::input(media, fields, false), fields, [this, key](const QByteArray &srt, const QByteArray &) {
        TranslationCues cues;
        const auto *detector = translation.detector();
        learn(key, detector && cues.read(srt) ? detector->detect(cues.lines()) : QString());
        if (!chosen && spoken.isEmpty()) from = suggestedSource();
        if (identify()) return;
        emit changed();
        emit identified();
    });
    emit changed();
    return true;
}

void SubtitleCreation::learn(const QString &key, const QString &language) {
    written.insert(key, language);
    relabel();
}

void SubtitleCreation::relabel() {
    for (auto &entry : subtitles) {
        auto fields = entry.toMap();
        const auto language = written.value(fields.value("key").toString());
        if (language.isEmpty()) continue;
        if (languageOf(fields).isEmpty()) {
            fields["lang"] = language;
            fields["unlabeled"] = true;
        } else if (languageOf(fields) != language) fields["disputed"] = true;
        fields["detected"] = language;
        entry = fields;
    }
}

QVariantMap SubtitleCreation::track(const QString &key) const {
    for (const auto &entry : subtitles)
        if (const auto fields = entry.toMap(); fields.value("key") == key) return fields;
    return {};
}

void SubtitleCreation::setMedia(const QString &video, bool hasVideo, const QVariantList &tracks, const QVariantList &texts) {
    const auto path = hasVideo ? video : QString();
    const auto heard = MediaExtraction::selectedTrack(tracks);
    const bool another = !samePath(path, media), retuned = heard.value("key") != audio.value("key");
    const auto shown = MediaExtraction::selectedTrack(subtitles).value("key");
    media = path;
    audio = heard;
    subtitles = texts;
    // Tracks of different videos can have the same key.
    if (another) { clear(); return; }
    relabel();
    // Downloads for a job nobody can see the source of any more.
    if (retuned && job && job->source == audioSource && (job->step == Step::Wait || job->step == Step::Download)) stop();
    const bool gone = !transcribes() && track(from).isEmpty();
    if (!job && (retuned || gone || shown != MediaExtraction::selectedTrack(subtitles).value("key"))) reset();
    else emit changed();
}

void SubtitleCreation::clear() {
    MediaExtraction::stop(reader);
    written.clear();
    stop();
    ran.invalidate();
    wasted = 0;
    askLanguage = false;
    reset();
}

void SubtitleCreation::subtitleChosen() {
    if (job) job->select = false;
    transcription.subtitleChosen();
    translation.subtitleChosen();
}

void SubtitleCreation::reset() {
    spoken.clear();
    picked.clear();
    chosen = false;
    to = suggestedTarget();
    from = suggestedSource();
    emit changed();
}

QString SubtitleCreation::suggestedTarget() const {
    const QSettings settings;
    const auto heard = languageOf(audio);
    for (const auto &choice : {TranscriptionLanguage::tag(TrackPreferences::defaultSubtitleLanguage()),
                               settings.value("translation/target").toString(),
                               TranscriptionLanguage::tag(QLocale::system().name()), QStringLiteral("en")}) {
        if (SubtitleLanguage::translationCodes().contains(choice) || (!choice.isEmpty() && choice == heard)) return choice;
    }
    return QStringLiteral("en");
}

void SubtitleCreation::keepTarget() {
    for (const auto &entry : targets()) if (entry.toMap().value("code") == to) return;
    to = suggestedTarget();
}

void SubtitleCreation::refresh() {
    freeMemory = memory();
    speech.refresh();
    translators.refresh();
    // After a failure, keep the choices for another try.
    if (!job && failure.isEmpty()) reset();
    identify();
    emit changed();
}

QString SubtitleCreation::suggestedSource() const {
    const bool audible = transcription.available();
    const auto heard = languageOf(audio);
    if (audible && heard == to) return audioSource;
    const auto best = textSource();
    if (!best.isEmpty()) return best;
    if (audible) return audioSource;
    const auto choices = sources();
    return choices.isEmpty() ? QString() : choices.first().toMap().value("key").toString();
}

bool SubtitleCreation::offers(const QString &key) const {
    const auto choices = sources();
    return std::any_of(choices.cbegin(), choices.cend(), [&](const QVariant &entry) { return entry.toMap().value("key") == key; });
}

QString SubtitleCreation::textSource(const QString &language) const {
    const auto heard = languageOf(audio);
    QString best;
    int rank = 0;
    for (const auto &entry : subtitles) {
        const auto fields = entry.toMap();
        const auto code = knownLanguage(fields);
        // Translating a translation adds its mistakes to the new ones.
        if ((language.isEmpty() ? code == to : code != language) || partial(fields) || fields.contains("translationId") ||
            !LocalTranslation::issue(media, fields).isEmpty()) continue;
        const int score = 1 + (fields.value("selected").toBool() ? 4 : 0) + (!heard.isEmpty() && code == heard ? 2 : 0);
        if (score > rank) { rank = score; best = fields.value("key").toString(); }
    }
    return best;
}

QVariantList SubtitleCreation::sources() const {
    QVariantList result;
    if (transcription.available()) {
        const auto code = languageOf(audio);
        const auto detail = code.isEmpty() ? audio.value("title").toString() : name(code);
        result.append(QVariantMap{{"key", audioSource},
            {"name", detail.isEmpty() || detail.compare("audio", Qt::CaseInsensitive) == 0 ? tr("Audio") : tr("Audio · %1").arg(detail)}});
    }
    QVariantList texts, others;
    for (const auto &entry : subtitles)
        if (LocalTranslation::issue(media, entry.toMap()).isEmpty()) (useful(entry.toMap()) ? texts : others).append(entry);
    if (result.isEmpty() && texts.isEmpty()) texts = others;
    QStringList names;
    for (const auto &entry : std::as_const(texts)) names << trackName(entry.toMap(), media);
    for (qsizetype i = 0; i < texts.size(); ++i) {
        const auto fields = texts[i].toMap();
        result.append(QVariantMap{{"key", fields.value("key")}, {"name", names.count(names[i]) > 1 ? trackName(fields, media, true) : names[i]}});
    }
    return result;
}

bool SubtitleCreation::useful(const QVariantMap &track) const {
    // Subtitles already in the chosen language have nothing to translate,
    // and a translation is better made from what it was translated from.
    return LocalTranslation::issue(media, track).isEmpty() &&
        (track.value("key") == from || ((knownLanguage(track) != to || track.contains("mixed")) && !track.contains("translationId")));
}

QVariantList SubtitleCreation::refused() const {
    QVariantList result;
    for (const auto &entry : subtitles) {
        const auto fields = entry.toMap();
        if (useful(fields)) continue;
        const auto reason = knownLanguage(fields) == to ? tr("Already in %1").arg(name(to))
            : !LocalTranslation::textual(fields) ? tr("Image subtitles")
            : fields.contains("translationId") ? tr("Already a translation") : tr("Can’t be read");
        const auto file = fileName(fields);
        result.append(QVariantMap{{"name", file.isEmpty() ? trackName(fields, media) : file}, {"reason", reason}});
    }
    return result;
}

QVariantMap SubtitleCreation::existing() const {
    QVariantMap best;
    for (const auto &entry : subtitles) {
        const auto fields = entry.toMap();
        // Its other languages are still to be translated.
        if (knownLanguage(fields) != to || partial(fields) || fields.value("key") == from) continue;
        if (best.isEmpty() || fields.value("selected").toBool()) best = fields;
    }
    if (best.isEmpty()) return {};
    const auto file = fileName(best), title = best.value("title").toString();
    auto text = !file.isEmpty() ? file + '.' : best.value("generated").toBool() ? title + '.'
        : title.isEmpty() || title.compare(name(to), Qt::CaseInsensitive) == 0 ? tr("They’re inside the video file.") : tr("“%1”, inside the video file.").arg(title);
    if (best.contains("unlabeled")) text += QLatin1Char(' ') + (file.isEmpty() ? tr("Player detected %1 in them.") : tr("Player detected %1 in this file.")).arg(name(to));
    return {{"trackId", best.value("trackId")}, {"language", name(to)}, {"selected", best.value("selected").toBool()}, {"text", text}};
}

QVariantList SubtitleCreation::targets() const {
    auto codes = SubtitleLanguage::translationCodes();
    // Dialogue can be transcribed in more languages than it can be translated into.
    for (const auto &heard : {languageOf(audio), transcribes() ? spoken : QString()})
        if (!heard.isEmpty() && heard != "auto" && !codes.contains(heard)) codes << heard;
    return named(codes);
}

QVariantList SubtitleCreation::named(QStringList codes) {
    std::sort(codes.begin(), codes.end(), [](const auto &a, const auto &b) { return name(a) < name(b); });
    QVariantList result;
    for (const auto &code : std::as_const(codes)) result.append(QVariantMap{{"code", code}, {"name", name(code)}});
    return result;
}

void SubtitleCreation::setTarget(const QString &code) {
    if (job || code == to || code.isEmpty()) return;
    to = code;
    // Keep a language that was corrected by hand along with its source.
    if (spoken.isEmpty()) from = suggestedSource();
    failure.clear();
    emit changed();
}

void SubtitleCreation::setSource(const QString &key) {
    if (job || key == from) return;
    from = key;
    chosen = true;
    spoken.clear();
    keepTarget();
    failure.clear();
    emit changed();
}

QVariantList SubtitleCreation::languages() const {
    if (transcribes()) return transcription.languages();
    // The model manages some languages without knowing their names, and Player can take one for a similar one.
    auto codes = SubtitleLanguage::translationCodes();
    auto others = translation.detector() ? translation.detector()->languages() : QStringList{};
    others << languageOf(track(from));
    for (const auto &code : std::as_const(others)) if (!code.isEmpty() && !codes.contains(code)) codes << code;
    return named(codes);
}

bool SubtitleCreation::asksLanguage() const {
    if (from.isEmpty() || transcribes()) return !from.isEmpty();
    const auto text = track(from);
    return text.contains("detected") || !SubtitleLanguage::translationCodes().contains(languageOf(text));
}

QString SubtitleCreation::language() const {
    if (!spoken.isEmpty()) return spoken;
    if (!transcribes() && track(from).contains("disputed")) return QStringLiteral("auto");
    const auto code = transcribes() ? written.value(audio.value("key").toString(), languageOf(audio)) : languageOf(track(from));
    return code.isEmpty() || (!transcribes() && !SubtitleLanguage::translationCodes().contains(code)) ? QStringLiteral("auto") : code;
}

QString SubtitleCreation::labeledLanguage() const { return transcribes() ? languageOf(audio) : QString(); }

QString SubtitleCreation::detectedLanguage() const {
    return transcribes() || track(from).contains("disputed") ? QString() : written.value(from);
}

bool SubtitleCreation::detecting() const {
    return reader && !transcribes() && languageOf(track(from)).isEmpty() && !written.contains(from);
}

bool SubtitleCreation::unsure() const {
    return !transcribes() && written.contains(from) && detectedLanguage().isEmpty();
}

void SubtitleCreation::setLanguage(const QString &code) {
    // Auto starts with what the label says. Choosing that settles it: the whole track is in this language.
    const auto next = code == "auto" ? QString() : code;
    if (job || next == spoken) return;
    spoken = next;
    keepTarget();
    failure.clear();
    askLanguage = false;
    emit changed();
}

QString SubtitleCreation::model() const {
    return picked.isEmpty() ? speech.usable(language()) : picked;
}

void SubtitleCreation::chooseModel(const QString &id) {
    if (job || !speech.find(id)) return;
    picked = id;
    failure.clear();
    emit changed();
}

bool SubtitleCreation::translates() const { return !transcribes() || language() != to; }

bool SubtitleCreation::translatesRest() const {
    return SubtitleLanguage::translationCodes().contains(to) &&
        translators.missing(translators.preferred(), false).value("ids").toStringList().isEmpty();
}

QString SubtitleCreation::plan() const {
    if (from.isEmpty()) return {};
    const auto code = language();
    if (!transcribes() && reader && code == "auto") return tr("Player is finding out which language these subtitles are in.");
    if (!transcribes() && code == to) return tr("Player will translate the parts that aren’t in %1.").arg(name(to));
    if (!transcribes())
        return code == "auto" ? tr("Player will translate these subtitles into %1.").arg(name(to))
                              : tr("Player will translate the %1 subtitles into %2.").arg(name(code), name(to));
    if (code == "auto")
        return tr("Player will transcribe the dialogue, then translate it if it isn’t in %1.").arg(name(to));
    if (code == to && !spoken.isEmpty()) return tr("Player will transcribe the %1 dialogue.").arg(name(code));
    if (code == to)
        return (translatesRest() ? tr("Player will transcribe the dialogue, then translate the parts that aren’t in %1.")
                                 : tr("Player will transcribe the dialogue. Parts that aren’t in %1 stay in their language.")).arg(name(to));
    return tr("Player will transcribe the %1 dialogue, then translate it into %2. You’ll get both.").arg(name(code), name(to));
}

QString SubtitleCreation::effort() const {
    if (from.isEmpty()) return {};
    if (transcribes() && translates())
        return tr("Player runs two heavy jobs, one after the other. Older or low-memory computers may be slow or unable to finish. "
                  "Transcribing alone is lighter.");
    return tr("Older or low-memory computers may be slow or unable to finish.");
}

QString SubtitleCreation::memoryWarning() const {
    if (freeMemory < 0 || from.isEmpty()) return {};
    const auto *listener = transcribes() ? speech.find(model()) : nullptr;
    const auto *translator = translates() ? translators.find(translators.preferred()) : nullptr;
    const qint64 hearing = listener ? listener->memory : 0, translating = translator ? translator->memory : 0;
    const auto need = std::max(hearing, translating);
    if (need <= freeMemory) return {};
    const auto text = tr("It needs about %1 and about %2 is free. Close other apps first.")
                          .arg(sizeLabel(need), sizeLabel(freeMemory));
    // Suggest a smaller model only if it would help.
    const auto light = speech.faster();
    const auto *lighter = hearing > freeMemory ? speech.find(light) : nullptr;
    if (!lighter || lighter->memory >= hearing || lighter->unsupported.contains(language())) return text;
    return text + QLatin1Char(' ') + tr("You can also choose Faster.");
}

QString SubtitleCreation::issue() const {
    if (job) return {};
    if (from.isEmpty()) return transcription.unavailable();
    const auto code = language();
    if (!transcribes() && code == to && !track(from).contains("mixed")) return tr("These subtitles are already in %1.").arg(name(to));
    if (transcribes()) {
        const auto wrong = transcription.languageIssue(model(), code);
        if (!wrong.isEmpty()) return wrong;
    }
    if (translates() && !SubtitleLanguage::translationCodes().contains(to))
        return tr("Player can’t translate into %1.").arg(name(to));
    if (transcribes() && code != "auto" && code != to && !SubtitleLanguage::translationCodes().contains(code))
        return tr("Player can’t translate from %1. Choose %1 to get the dialogue as it’s spoken.").arg(name(code));
    return {};
}

QVariantMap SubtitleCreation::together(const QList<QVariantMap> &all) {
    QStringList names, ids, links;
    qint64 bytes = 0;
    for (const auto &files : all) {
        names += files.value("names").toStringList();
        ids += files.value("ids").toStringList();
        links += files.value("links").toStringList();
        bytes += files.value("bytes").toLongLong();
    }
    return {{"names", names}, {"ids", ids}, {"links", links}, {"bytes", bytes}, {"size", sizeLabel(bytes)}};
}

QVariantMap SubtitleCreation::missing() const {
    QList<QVariantMap> files;
    if (!from.isEmpty()) {
        if (transcribes()) files << speech.missing(model(), speech.extraPass());
        if (translates()) files << translators.missing(translators.preferred(), false);
    }
    return together(files);
}

QString SubtitleCreation::suggestion() const {
    const auto wanted = TranscriptionLanguage::tag(TrackPreferences::defaultSubtitleLanguage());
    if (wanted.isEmpty() || !SubtitleLanguage::translationCodes().contains(wanted) || !available() || has(wanted)) return {};
    return name(wanted);
}

bool SubtitleCreation::has(const QString &language) const {
    return std::any_of(subtitles.cbegin(), subtitles.cend(), [&](const QVariant &entry) {
        return knownLanguage(entry.toMap()) == language && !partial(entry.toMap());
    });
}

void SubtitleCreation::start(const QStringList &approved) {
    if (job) return;
    failure = issue();
    if (from.isEmpty() || !failure.isEmpty()) { emit changed(); return; }
    // The queue can be using the models. This job then starts after the queue's current video.
    const bool waits = turn && !turn->take(this, true);
    const auto needed = missing().value("ids").toStringList();
    QString problem;
    if (!waits && (speech.busy() || translators.busy())) problem = tr("Wait for the model to finish preparing.");
    else if (!needed.isEmpty() && needed != approved) problem = tr("Download or link the required models in Settings.");
    if (!problem.isEmpty()) {
        if (turn) turn->leave(this);
        stop(problem);
        return;
    }
    QSettings().setValue("translation/target", to);
    askLanguage = false;
    // The job looks at the text itself.
    MediaExtraction::stop(reader);
    ran.invalidate();
    wasted = 0;
    job = std::make_unique<Job>();
    job->source = from;
    job->from = language();
    job->certain = !spoken.isEmpty();
    // The model gets no name for a language it isn't made for.
    if (!transcribes() && !SubtitleLanguage::translationCodes().contains(job->from)) job->from = QStringLiteral("auto");
    job->to = to;
    job->model = model();
    job->enhanced = speech.extraPass();
    job->track = track(from);
    job->approved = needed;
    if (waits) begin(Step::Wait);
    else prepare();
}

void SubtitleCreation::prepare() {
    const bool listens = job->source == audioSource;
    // Settings can't take away what a later step needs.
    QStringList listening;
    if (listens) {
        listening << job->model;
        if (job->enhanced) listening << speech.detector();
    }
    speech.reserve(listening);
    translators.reserve(!listens || job->from != job->to ? QStringList{translators.preferred()} : QStringList{});
    begin(Step::Download);
    advance();
}

void SubtitleCreation::begin(Step step) {
    job->step = step;
    since = -1;
    emit changed();
}

// A failed attempt may have started before the clock did, when the helper took a while to show progress.
void SubtitleCreation::forget(double seconds) {
    if (ran.isValid()) wasted += std::min(seconds, ran.elapsed() / 1000. - wasted);
}

void SubtitleCreation::check() {
    if (job) {
        // Settings can start another transfer as soon as this one ends.
        if (job->fetching && !job->fetching->busy()) job->fetching = nullptr;
        const auto done = progress();
        if (done < 0) since = -1;
        else if (since < 0 || done < since) { since = done; clock.start(); }
        if (!ran.isValid() && overall() >= 0) ran.start();
        // A job reports its result while it's still winding down.
        if (!std::exchange(queued, true)) QMetaObject::invokeMethod(this, [this] { queued = false; advance(); }, Qt::QueuedConnection);
        // Until then its progress is that of a job that hasn't started.
        if ((job->step == Step::Transcribe && !transcription.busy()) || (job->step == Step::Translate && !translation.busy())) return;
    }
    emit changed();
}

void SubtitleCreation::advance() {
    if (!job || transcription.busy() || translation.busy() || speech.busy() || translators.busy()) return;
    if (job->step == Step::Wait) {
        if (turn->take(this, true)) prepare();
        return;
    }
    const bool listens = job->source == audioSource;
    if (job->step == Step::Download) {
        for (auto *models : {&speech, &translators}) {
            if (models == &speech ? !listens : listens && job->from == job->to) continue;
            const auto files = models == &speech ? speech.missing(job->model, job->enhanced)
                                                 : translators.missing(translators.preferred(), false);
            const auto ids = files.value("ids").toStringList();
            if (ids.isEmpty()) continue;
            // Tried already and still missing: it failed, or was cancelled in Settings.
            if (job->fetched.contains(models)) { stop(models->formError()); return; }
            // A file can disappear after the question was answered.
            for (const auto &id : ids) {
                if (job->approved.contains(id)) continue;
                stop(tr("A model file is missing. Try again to see what Player needs to download."));
                return;
            }
            job->fetched << models;
            job->fetching = models;
            models->download(ids);
            return;
        }
        if (listens) transcribe();
        else translate(job->track, job->from);
    } else if (job->step == Step::Transcribe) {
        if (!transcription.error().isEmpty() || transcription.resultPath().isEmpty()) {
            askLanguage = transcription.needsLanguage();
            stop(transcription.error());
            return;
        }
        const auto heard = transcription.resultLanguage();
        // The label can be wrong. A second try then knows what it needs.
        if (!job->certain) written.insert(audio.value("key").toString(), heard);
        // Scenes in other languages are translated too, if that needs no download. Otherwise the result offers it.
        const bool rest = heard == job->to && transcription.resultMixed() && translatesRest();
        if (heard == job->to && !rest) {
            if (job->select) transcription.show();
            translation.forget();
            stop();
            emit created();
            return;
        }
        for (const auto &entry : std::as_const(subtitles)) {
            const auto fields = entry.toMap();
            if (QFileInfo(fields.value("external").toString()) != QFileInfo(transcription.resultPath())) continue;
            job->certain = true;
            translate(fields, SubtitleLanguage::translationCodes().contains(heard) ? heard : QStringLiteral("auto"));
            return;
        }
        stop(tr("Couldn’t open the new subtitles. Try again."));
    } else {
        const auto reason = translation.error();
        const bool done = reason.isEmpty() && !translation.resultPath().isEmpty();
        const bool kept = !done && !reason.isEmpty() && listens;
        if (!translation.detected().isEmpty()) learn(job->source, translation.detected());
        askLanguage = translation.needsLanguage();
        if (kept && job->select && transcription.resultLanguage() == job->to) transcription.show();
        stop(kept ? tr("%1 The %2 subtitles were kept.").arg(reason, name(transcription.resultLanguage())) : reason);
        if (!done) return;
        if (!listens) transcription.forget();
        emit created();
    }
}

void SubtitleCreation::transcribe() {
    begin(Step::Transcribe);
    // Without a language chosen by hand, a translation can follow and is what appears then.
    transcription.start(job->model, job->enhanced, job->from, job->select && job->certain && job->from == job->to, job->certain);
}

void SubtitleCreation::translate(const QVariantMap &track, const QString &language) {
    begin(Step::Translate);
    translation.start(track, language, job->to, job->select, job->certain);
}

void SubtitleCreation::translateRest() {
    for (const auto &entry : std::as_const(subtitles)) {
        const auto fields = entry.toMap();
        if (job || QFileInfo(fields.value("external").toString()) != QFileInfo(transcription.resultPath())) continue;
        const auto key = fields.value("key").toString();
        reset();
        setTarget(languageOf(fields));
        setSource(key);
        return;
    }
}

void SubtitleCreation::cancel() {
    if (!job) return;
    stop();
}

void SubtitleCreation::stop(const QString &reason) {
    const auto retired = std::move(job);
    since = -1;
    failure = reason;
    // A job that's still waiting has nothing to give back. The models are in use by another one.
    if (retired && retired->step != Step::Wait) {
        // Cancelling a finished job would clear what it has to say.
        if (retired->step == Step::Download) {
            if (retired->fetching && retired->fetching->busy()) retired->fetching->cancel();
        } else if (transcription.busy()) transcription.cancel();
        else if (translation.busy()) translation.cancel();
        speech.reserve({});
        translators.reserve({});
    }
    if (retired && turn) turn->leave(this);
    emit changed();
}

double SubtitleCreation::progress() const {
    if (!job || job->step == Step::Wait) return -1;
    if (job->step == Step::Download) return speech.busy() ? speech.progress() : translators.progress();
    return job->step == Step::Transcribe ? transcription.progress() : translation.progress();
}

bool SubtitleCreation::translatesOthers() const {
    return job->step == Step::Transcribe && job->from == job->to && transcription.hearsOthers() && translatesRest();
}

double SubtitleCreation::overall() const {
    if (!job || job->step == Step::Wait || job->step == Step::Download) return -1;
    const auto done = progress();
    if (job->source != audioSource) return done;
    if (job->step == Step::Translate) return job->from == job->to ? .9 + std::max(0., done) / 10 : .5 + std::max(0., done) / 2;
    // Until Player has heard the language, there may be a second step.
    if (job->from != job->to) return done / 2;
    // Translating only the parts in other languages takes little, and is known when Player gets to them.
    constexpr auto once = LocalTranscription::onceHeard;
    return translatesOthers() ? once + (done - once) / 2 : done;
}

QString SubtitleCreation::activity() const {
    if (!job) return {};
    if (job->step == Step::Wait) return tr("Waiting for another video’s subtitles…");
    if (job->step == Step::Download) return speech.busy() ? speech.status() : translators.busy() ? translators.status() : tr("Preparing…");
    const auto text = job->step == Step::Transcribe ? transcription.status() : translation.status();
    return text.isEmpty() ? tr("Preparing…") : text;
}

QString SubtitleCreation::status() const {
    const auto part = stage();
    return part.isEmpty() ? activity() : part + QStringLiteral(" · ") + activity();
}

QString SubtitleCreation::stage() const {
    if (!job || job->step == Step::Wait || job->step == Step::Download || job->source != audioSource || job->from == job->to) return {};
    if (job->step == Step::Translate) return tr("Step 2 of 2");
    // Without knowing the language there may be only one step.
    return job->from == "auto" ? QString() : tr("Step 1 of 2");
}

QString SubtitleCreation::timeText(double seconds) {
    if (seconds < 0) return {};
    const int minutes = int(std::ceil(seconds / 60));
    return seconds < 60 ? tr("Less than a minute left")
        : minutes < 90 ? tr("About %n min left", nullptr, minutes) : tr("About %1 h left").arg(QLocale().toString(minutes / 60., 'f', 1));
}

QString SubtitleCreation::timeLeft() const {
    const auto done = progress();
    // Early figures jump around too much to show.
    if (!job || since < 0 || clock.elapsed() < 5000 || done - since < .03) return {};
    const auto left = timeText(clock.elapsed() / 1000. * (1 - done) / (done - since));
    if (job->step != Step::Transcribe || (job->from == job->to && !translatesOthers()) || job->from == "auto") return left;
    return tr("%1 in this step").arg(left);
}
