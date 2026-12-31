#include "SubtitleBatch.h"
#include "MediaExtraction.h"
#include "MediaTypes.h"
#include "SubtitleLanguage.h"
#include "TranscriptionLanguage.h"
#include <algorithm>

using TranscriptionLanguage::name;

namespace {
QString baseName(const QString &file) { return QFileInfo(file).completeBaseName(); }
}

SubtitleBatch::SubtitleBatch(SubtitleQueue &queue, TranscriptionModels &speech, TranscriptionModels &translators,
                             LocalTranslation::Detector detector, Show show, SubtitleCreation::Memory memory)
    : queue(queue), speech(speech), translators(translators), show(std::move(show)),
      transcription(speech, record, [](const GeneratedSubtitle &, bool, const auto &done) { done(false); }),
      translation(translators, record, [](const GeneratedSubtitle &, bool, const auto &done) { done(false); }, {}, {}, std::move(detector)),
      creation(transcription, translation, speech, translators, std::move(memory)), to(creation.target()) {
    for (auto *models : {&speech, &translators}) connect(models, &TranscriptionModels::changed, this, &SubtitleBatch::later);
}

SubtitleBatch::~SubtitleBatch() { MediaExtraction::stop(probe); }

void SubtitleBatch::open(const QStringList &files) {
    clear();
    auto sorted = files;
    sortNaturally(sorted);
    for (const auto &file : std::as_const(sorted)) {
        const auto path = QFileInfo(file).absoluteFilePath();
        if (tally([&](const Video &video) { return video.file == path; })) continue;
        Video video;
        video.file = path;
        videos.append(video);
    }
    to = creation.target();
    next = videos.isEmpty() ? -1 : 0;
    read();
}

void SubtitleBatch::clear() {
    MediaExtraction::stop(probe);
    asking.drop();
    next = -1;
    videos.clear();
    from.clear();
    spoken.clear();
    picked.clear();
    rest();
    creation.reset();
    emit changed();
}

void SubtitleBatch::read() {
    emit changed();
    if (next < 0) return;
    const auto file = videos[next].file;
    asking.ask([file] { return PlaybackStore().load(file); }, [this, file](const PlaybackRecord &record) {
        videos[next].record = record;
        VideoTracks::read(this, probe, asking, file, record, [this](const VideoTracks &found) {
            auto &video = videos[next];
            video.tracks = found;
            video.read = true;
            weigh(video);
            rest();
            if (++next == videos.size()) next = -1;
            read();
        });
    });
}

void SubtitleBatch::later() {
    if (videos.isEmpty() || std::exchange(queued, true)) return;
    QMetaObject::invokeMethod(this, [this] { queued = false; weighAll(); }, Qt::QueuedConnection);
}

void SubtitleBatch::weighAll() {
    for (auto &video : videos) if (video.read) weigh(video);
    rest();
    emit changed();
}

SubtitleQueue::Choice SubtitleBatch::choice(const Video &video) const {
    SubtitleQueue::Choice wanted;
    wanted.target = to;
    wanted.source = video.source.isEmpty() ? from : video.source;
    // One language for all of them is only for the ones that follow the form.
    if (video.source.isEmpty() && from == "audio") wanted.language = spoken;
    wanted.model = picked;
    return wanted;
}

void SubtitleBatch::weigh(Video &video) {
    video.unsure = video.unread = video.listens = video.translates = false;
    video.made = video.note = video.model = video.warning = video.heard = QString();
    video.sources.clear();
    video.refused.clear();
    video.written.clear();
    const auto &found = video.tracks;
    if (!found.hasVideo) {
        video.state = State::Failed;
        video.made = tr("Can’t be read");
        video.note = tr("Player can’t read this video.");
        return;
    }
    record = video.record;
    translation.setSource(video.file, found.subtitles);
    transcription.setSource(video.file, true, found.duration, found.audio, found.start);
    creation.setMedia(video.file, true, found.audio, found.subtitles);
    creation.reset();
    creation.setTarget(to);
    video.heard = TranscriptionLanguage::tag(MediaExtraction::selectedTrack(found.audio)["lang"].toString());
    video.sources = creation.sources();
    video.refused = creation.refused();
    for (const auto &entry : found.subtitles) {
        const auto code = TranscriptionLanguage::tag(entry.toMap()["lang"].toString());
        if (!code.isEmpty() && code != to && !video.written.contains(code) && !creation.textSource(code).isEmpty()) video.written << code;
    }
    // Subtitles that are now in the wanted language have nothing to translate.
    if (!video.source.isEmpty() && !creation.offers(video.source)) video.source.clear();
    const auto wanted = choice(video);
    const bool unknown = !SubtitleQueue::settled(creation, wanted) && !creation.unlabeled().isEmpty();
    const bool has = creation.has(to);
    const auto planned = SubtitleQueue::plan(creation, transcription, wanted);
    const bool either = unknown && (planned.state != State::Waiting || creation.transcribes());
    video.unread = either && !translation.detector();
    video.unsure = either && translation.detector();
    video.state = video.unsure ? State::Waiting : planned.state;
    if (video.state == State::Waiting) {
        video.listens = creation.transcribes() && (wanted.source.isEmpty() || wanted.source == "audio");
        video.translates = !video.listens || creation.translates();
        if (video.listens) {
            video.model = creation.model();
            video.warning = creation.memoryWarning();
        }
        if (video.unsure) video.made = tr("Subtitles · Player will check the language");
        else if (video.listens && !wanted.language.isEmpty()) video.made = tr("Audio · %1").arg(name(wanted.language));
        else if (!creation.transcribes()) video.made = creation.language() == "auto" ? tr("Subtitles") : tr("%1 subtitles").arg(name(creation.language()));
        else for (const auto &entry : creation.sources())
            if (const auto fields = entry.toMap(); fields["key"] == creation.source()) video.made = fields["name"].toString();
        return;
    }
    video.note = planned.note;
    if (planned.state != State::Skipped) video.made = creation.available() ? tr("Can’t be used") : tr("No audio or text subtitles");
    else if (has && wanted.source.isEmpty()) {
        video.note.clear();
        video.made = tr("Already in %1 · Skipped").arg(name(to));
    } else video.made = tr("No %1 subtitles · Skipped").arg(name(wanted.source));
}

int SubtitleBatch::tally(const std::function<bool(const Video &)> &test) const {
    return int(std::count_if(videos.cbegin(), videos.cend(), test));
}

int SubtitleBatch::count() const { return tally([](const Video &video) { return video.ready(); }); }

QString SubtitleBatch::title() const {
    if (videos.isEmpty()) return {};
    if (videos.size() == 1) return baseName(videos.first().file);
    const auto amount = tr("%1 videos").arg(videos.size());
    const auto series = show ? show(videos.first().file) : QString();
    if (series.isEmpty() || tally([&](const Video &video) { return show(video.file) == series; }) != videos.size()) return amount;
    return series + QStringLiteral(" · ") + amount;
}

QString SubtitleBatch::summary() const {
    if (reading()) return tr("Looking at the videos… %1 of %2").arg(next + 1).arg(videos.size());
    QStringList parts;
    const auto add = [&](const QString &text, const std::function<bool(const Video &)> &test) {
        if (const int n = tally(test)) parts << text.arg(n);
    };
    add(tr("%1 from subtitles"), [](const Video &video) { return video.ready() && !video.unsure && !video.listens; });
    add(tr("%1 from audio"), [](const Video &video) { return video.ready() && !video.unsure && video.listens; });
    add(tr("%1 to check first"), [](const Video &video) { return video.ready() && video.unsure; });
    if (const int n = tally([](const Video &video) { return !video.out && video.state == State::Skipped && video.note.isEmpty(); }))
        parts << tr("%1 already in %2").arg(n).arg(name(to));
    add(tr("%1 left out"), [](const Video &video) { return video.out || !video.note.isEmpty(); });
    return parts.join(QStringLiteral(" · "));
}

QVariantList SubtitleBatch::rows() const {
    QVariantList rows;
    for (const auto &video : videos) {
        QStringList choices{from.isEmpty() ? tr("Auto detect") : tr("Same as the others")};
        int chosen = video.out ? int(video.sources.size()) + 1 : 0;
        for (qsizetype i = 0; i < video.sources.size(); ++i) {
            const auto fields = video.sources[i].toMap();
            choices << fields["name"].toString();
            if (!video.out && fields["key"] == video.source) chosen = int(i) + 1;
        }
        choices << tr("Leave out");
        rows.append(QVariantMap{{"name", baseName(video.file)}, {"read", video.read}, {"choices", choices}, {"choice", chosen}, {"refused", video.refused},
                                {"made", !video.read ? QString() : video.out ? tr("Left out") : video.made}});
    }
    return rows;
}

void SubtitleBatch::choose(int index, int choice) {
    if (index < 0 || index >= videos.size() || !videos[index].read) return;
    auto &video = videos[index];
    video.out = choice > video.sources.size();
    video.source = choice > 0 && !video.out ? video.sources[choice - 1].toMap()["key"].toString() : QString();
    weigh(video);
    rest();
    emit changed();
}

QVariantMap SubtitleBatch::leftOut() const {
    QStringList lines;
    int n = 0;
    // A line for each reason, with the videos it's about.
    QList<std::pair<QString, QStringList>> reasons;
    for (const auto &video : videos) {
        if (!video.read || video.out || video.note.isEmpty()) continue;
        ++n;
        auto known = std::find_if(reasons.begin(), reasons.end(), [&](const auto &entry) { return entry.first == video.note; });
        if (known == reasons.end()) reasons.append({video.note, {baseName(video.file)}});
        else known->second << baseName(video.file);
    }
    if (!n) return {};
    for (const auto &[reason, names] : std::as_const(reasons)) {
        const bool many = names.size() > 3;
        auto list = QStringList(names.mid(0, many ? 2 : 3)).join(", ");
        if (many) list = tr("%1 and %2 more").arg(list).arg(names.size() - 2);
        lines << list + ": " + reason;
    }
    return {{"title", n == 1 ? tr("1 video is left out") : tr("%1 videos are left out").arg(n)}, {"text", lines.join('\n')}};
}

bool SubtitleBatch::unread() const { return tally([](const Video &video) { return !video.out && video.unread; }) > 0; }

QVariantList SubtitleBatch::targets() const {
    auto codes = SubtitleLanguage::translationCodes();
    // Dialogue can be transcribed in more languages than it can be translated into.
    for (const auto &video : videos) if (!video.heard.isEmpty() && !codes.contains(video.heard)) codes << video.heard;
    if (!codes.contains(to)) codes << to;
    return SubtitleCreation::named(codes);
}

void SubtitleBatch::setTarget(const QString &code) {
    if (code == to || code.isEmpty()) return;
    to = code;
    if (from == to) from.clear();
    weighAll();
}

QVariantList SubtitleBatch::sources() const {
    QStringList codes;
    bool audible = false;
    for (const auto &video : videos) {
        for (const auto &entry : video.sources) audible |= entry.toMap()["key"] == "audio";
        for (const auto &code : video.written) if (!codes.contains(code)) codes << code;
    }
    if (!from.isEmpty() && from != "audio" && !codes.contains(from)) codes << from;
    QVariantList result{QVariantMap{{"key", ""}, {"name", tr("Auto detect")}}};
    if (audible || from == "audio") result.append(QVariantMap{{"key", "audio"}, {"name", tr("Audio")}});
    for (const auto &entry : SubtitleCreation::named(codes)) {
        const auto fields = entry.toMap();
        result.append(QVariantMap{{"key", fields["code"]}, {"name", tr("%1 subtitles").arg(fields["name"].toString())}});
    }
    return result;
}

void SubtitleBatch::setSource(const QString &key) {
    if (key == from) return;
    from = key;
    spoken.clear();
    weighAll();
}

void SubtitleBatch::setLanguage(const QString &code) {
    const auto next = code == "auto" ? QString() : code;
    if (next == spoken) return;
    spoken = next;
    weighAll();
}

QString SubtitleBatch::model() const {
    if (!picked.isEmpty()) return picked;
    for (const auto &video : videos) if (video.ready() && !video.model.isEmpty()) return video.model;
    return speech.usable(language());
}

void SubtitleBatch::chooseModel(const QString &id) {
    if (!speech.find(id) || id == picked) return;
    picked = id;
    weighAll();
}

bool SubtitleBatch::transcribes() const { return tally([](const Video &video) { return video.ready() && video.listens; }) > 0; }

QString SubtitleBatch::plan() const {
    if (from.isEmpty()) return tr("Player will translate the subtitles a video already has, or use its audio if there are none.");
    if (from != "audio") return tr("Player will translate the %1 subtitles into %2.").arg(name(from), name(to));
    if (spoken.isEmpty()) return tr("Player will transcribe the dialogue, then translate it if it isn’t in %1.").arg(name(to));
    if (spoken == to) return tr("Player will transcribe the %1 dialogue.").arg(name(spoken));
    return tr("Player will transcribe the %1 dialogue, then translate it into %2.").arg(name(spoken), name(to));
}

QString SubtitleBatch::memoryWarning() const {
    for (const auto &video : videos) if (video.ready() && !video.warning.isEmpty()) return video.warning;
    return {};
}

QString SubtitleBatch::issue() const {
    if (reading() || count()) return {};
    if (tally([](const Video &video) { return video.state == State::Skipped && video.note.isEmpty(); }) == videos.size())
        return videos.size() == 1 ? tr("This video already has %1 subtitles.").arg(name(to)) : tr("All of these videos already have %1 subtitles.").arg(name(to));
    return tr("None of these videos will get subtitles with these choices.");
}

QVariantMap SubtitleBatch::missing() const {
    QList<QVariantMap> files;
    QStringList models;
    bool translates = false;
    for (const auto &video : videos) {
        if (!video.ready()) continue;
        translates |= video.translates;
        if (video.model.isEmpty() || models.contains(video.model)) continue;
        // The files that every model shares only count once.
        files << speech.missing(video.model, models.isEmpty() && speech.extraPass());
        models << video.model;
    }
    if (translates) files << translators.missing(translators.preferred(), false);
    return SubtitleCreation::together(files);
}

void SubtitleBatch::refresh() {
    rest();
    creation.refresh();
    later();
}

void SubtitleBatch::start(const QStringList &approved) {
    if (reading() || !count()) return;
    // The list from last time is done with.
    queue.clear();
    auto models = approved;
    for (const auto &video : std::as_const(videos))
        if (video.ready()) queue.add({video.file}, choice(video), std::exchange(models, {}));
    emit started();
}
