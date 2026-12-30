#include "SubtitleQueue.h"
#include "MediaExtraction.h"
#include "TranscriptionLanguage.h"
#include <QDir>
#include <QStorageInfo>
#include <algorithm>

namespace {
qint64 freeSpace(const QString &folder) {
    const QStorageInfo storage(folder);
    return storage.isValid() ? storage.bytesAvailable() : -1;
}
}

SubtitleQueue::SubtitleQueue(TranscriptionModels &speech, TranscriptionModels &translators, SubtitleTurn &turn, Setup choices)
    : speech(speech), translators(translators), turn(turn),
      setup{choices.keep ? choices.keep : Keep(store), choices.space ? choices.space : Space(freeSpace), choices.programs},
      set(std::make_unique<SubtitleWork>(speech, translators, setup.programs, SubtitleWork::Owner{&record,
          [this](const GeneratedSubtitle &track, bool, const auto &done) { attach(track, done); }})) {
    follow();
    // A video opened by the user goes first, and so do downloads started in Settings.
    connect(&turn, &SubtitleTurn::freed, this, &SubtitleQueue::next, Qt::QueuedConnection);
    for (auto *models : {&speech, &translators}) connect(models, &TranscriptionModels::changed, this, &SubtitleQueue::next, Qt::QueuedConnection);
    connect(qApp, &QCoreApplication::aboutToQuit, this, &SubtitleQueue::stop);
}

SubtitleQueue::~SubtitleQueue() {
    running = false;
    MediaExtraction::stop(probe);
}

void SubtitleQueue::follow() {
    const auto *creation = &set->creation;
    connect(creation, &SubtitleCreation::created, this, [this] { made = true; });
    connect(creation, &SubtitleCreation::identified, this, [this] { if (current >= 0 && !running) decide(); });
    connect(creation, &SubtitleCreation::changed, this, [this] {
        if (!running) return;
        // The job says that it's done before it says whether there's a result.
        if (!set->creation.busy()) QMetaObject::invokeMethod(this, &SubtitleQueue::settle, Qt::QueuedConnection);
        emit changed();
    });
}

qsizetype SubtitleQueue::find(const QString &video) const {
    const auto wanted = QFileInfo(video).absoluteFilePath();
    for (qsizetype i = 0; i < videos.size(); ++i) if (samePath(videos[i].file, wanted)) return i;
    return -1;
}

int SubtitleQueue::count(State state) const {
    return int(std::count_if(videos.cbegin(), videos.cend(), [state](const Item &item) { return item.state == state; }));
}

bool SubtitleQueue::active() const { return count(State::Waiting) + count(State::Working) > 0; }

bool SubtitleQueue::failed() const { return count(State::Failed) > 0; }

bool SubtitleQueue::unsaved() const {
    return std::any_of(videos.cbegin(), videos.cend(), [](const Item &item) {
        return item.state == State::Ready && !item.result.path.isEmpty() && item.result.path == item.result.cache;
    });
}

void SubtitleQueue::update() {
    emit listed();
    emit changed();
}

QVariantList SubtitleQueue::rows() const {
    static const QHash<State, QString> names{{State::Waiting, "waiting"}, {State::Working, "working"}, {State::Ready, "ready"},
        {State::Skipped, "skipped"}, {State::Failed, "failed"}, {State::Stopped, "stopped"}};
    QVariantList rows;
    for (const auto &item : videos)
        rows.append(QVariantMap{{"file", item.file}, {"name", QFileInfo(item.file).completeBaseName()}, {"state", names[item.state]},
                                {"note", item.note}, {"needsLanguage", item.needsLanguage}});
    return rows;
}

QString SubtitleQueue::summary() const {
    if (!active()) {
        QStringList parts;
        if (const int n = count(State::Ready)) parts << tr("%1 ready").arg(n);
        if (const int n = count(State::Failed)) parts << tr("%1 didn’t work").arg(n);
        if (const int n = count(State::Skipped)) parts << tr("%1 skipped").arg(n);
        if (const int n = count(State::Stopped)) parts << tr("%1 stopped").arg(n);
        return parts.join(QStringLiteral(" · "));
    }
    const auto done = videos.size() - count(State::Waiting) - count(State::Working);
    auto text = tr("%1 of %2").arg(done + 1).arg(videos.size());
    if (progress() >= 0) text += QStringLiteral(" · %1%").arg(int(progress() * 100));
    // Someone may not open the list until the end.
    if (const int n = count(State::Failed)) text += QStringLiteral(" · ") + tr("%1 didn’t work").arg(n);
    return text;
}

QString SubtitleQueue::outcome() const {
    if (active()) return {};
    QStringList parts, languages;
    for (const auto &item : videos)
        if (item.state == State::Ready && !languages.contains(item.result.language)) languages << item.result.language;
    if (const int n = count(State::Ready)) {
        const auto made = languages.size() == 1 ? tr("%1 subtitles").arg(TranscriptionLanguage::name(languages.first())) : tr("new subtitles");
        parts << (n == 1 ? tr("1 video now has %1.").arg(made) : tr("%1 videos now have %2.").arg(n).arg(made));
    }
    if (const int n = count(State::Failed)) parts << tr("%1 didn’t work.").arg(n);
    if (const int n = count(State::Skipped)) parts << tr("%1 skipped.").arg(n);
    if (const int n = count(State::Stopped)) parts << tr("%1 stopped.").arg(n);
    return parts.join(' ');
}

double SubtitleQueue::remaining(double elapsed, double done, double usual, int waiting) {
    // Early figures jump around too much to show.
    const bool known = elapsed >= 30 && done >= .05;
    if (usual <= 0 && !known) return -1;
    const double each = usual > 0 ? usual : elapsed / done;
    return (known ? elapsed / done * (1 - done) : std::max(0., each - elapsed)) + each * waiting;
}

QString SubtitleQueue::timeLeft() const {
    if (!active() || !obstacle.isEmpty()) return {};
    return SubtitleCreation::timeText(remaining(set->creation.worked(), progress(), timed ? spent / timed : 0, count(State::Waiting)));
}

QVariantList SubtitleQueue::languages() const {
    auto list = set->transcription.languages();
    list.removeIf([](const QVariant &entry) { return entry.toMap()["code"] == "auto"; });
    return list;
}

void SubtitleQueue::clear() {
    if (active()) return;
    videos.clear();
    spent = timed = 0;
    update();
}

void SubtitleQueue::saveBeside() {
    if (copying.waiting()) return;
    for (const auto &item : std::as_const(videos)) {
        if (item.state != State::Ready || item.result.path != item.result.cache) continue;
        struct Copy {
            std::optional<GeneratedSubtitle> track;
            // Player opens it by its canonical path.
            QString file;
            PlaybackRecord saved;
        };
        copying.ask([file = item.file, track = item.result] {
            const auto path = QFileInfo(file).canonicalFilePath();
            return Copy{track.copyTo(QFileInfo(file).absolutePath(), file), path, PlaybackStore().load(path)};
        }, [this, file = item.file, id = item.result.id](const Copy &copy) {
            const auto index = find(file);
            // It can have been made anew meanwhile.
            if (index < 0 || videos[index].result.id != id) return;
            auto &item = videos[index];
            if (!copy.track || copy.track->path.isEmpty()) item.note = tr("Couldn’t save a copy beside this video.");
            else if (!setup.keep(copy.file, *copy.track, copy.saved)) item.note = tr("The copy was saved, but Player couldn’t switch to it.");
            else {
                item.note.clear();
                item.result = *copy.track;
            }
            update();
        });
    }
}

void SubtitleQueue::add(const QStringList &files, const Choice &choice, const QStringList &models) {
    for (const auto &file : files) {
        const auto index = find(file);
        const Item item{QFileInfo(file).absoluteFilePath(), choice};
        if (index < 0) videos.append(item);
        else if (index != current) videos[index] = item;
    }
    resume(models);
}

void SubtitleQueue::takeOver(std::unique_ptr<SubtitleWork> &open, const QString &video, const VideoTracks &found) {
    auto &job = open->creation;
    if (!job.busy()) return;
    const Item item{video, {job.target(), job.source(), job.chosenLanguage(), job.model()}, State::Waiting, {}, false, {}, true, job.switches()};
    const auto models = job.approved();
    const auto index = find(video);
    // The list is making other subtitles for it already.
    if (index >= 0 && index == current) {
        videos[index].then = item.choice;
        return resume(models);
    }
    if (index >= 0) {
        videos.removeAt(index);
        if (current > index) --current;
    }
    // Someone wanted these first.
    const auto place = std::find_if(videos.cbegin(), videos.cend(), [](const Item &item) { return item.state == State::Waiting; }) - videos.cbegin();
    videos.insert(place, item);
    if (current >= place) ++current;
    if (job.waiting()) return resume(models);
    // The job had its turn, so nothing else here did.
    current = place;
    record = *open->owner.record;
    tracks = found;
    running = true;
    made = false;
    videos[current].state = State::Working;
    // What's ready so far is with the video already.
    if (const auto &part = open->transcription.result(); record.generatedSubtitles().contains(part.id)) {
        videos[current].result = part;
        kept = part.path;
    }
    set->creation.disconnect(this);
    turn.pass(&job, this);
    SubtitleWork::trade(open, set);
    follow();
    resume(models);
}

void SubtitleQueue::giveBack(std::unique_ptr<SubtitleWork> &open, const QString &video, const VideoTracks &found) {
    const auto index = find(video);
    if (index < 0 || !videos[index].opened || videos[index].then || open->creation.busy()) return;
    if (index == current && running) {
        // It's about to say how it ended, or its next step needs subtitles that the player is still loading.
        const auto part = set->transcription.resultPath();
        if (!set->creation.busy() || (!part.isEmpty() && !found.has(part))) return;
        // The video can have another audio track selected now, which would stop the job.
        if (MediaExtraction::selectedTrack(found.audio).value("key") != MediaExtraction::selectedTrack(tracks.audio).value("key")) return;
        set->creation.disconnect(this);
        turn.pass(this, &set->creation);
        if (!videos.takeAt(index).switches) set->creation.subtitleChosen();
        SubtitleWork::trade(open, set);
        follow();
        open->show(video, found);
        release();
        return;
    }
    const bool started = index == current;
    if ((!started && videos[index].state != State::Waiting) || !obstacle.isEmpty() || speech.busy() || translators.busy()) return;
    const auto item = videos[index];
    auto &creation = open->creation;
    // The queue says what's wrong with it when it gets there.
    if (!creation.offers(item.choice.source)) return;
    if (plan(creation, open->transcription, item.choice).state != State::Waiting) return creation.reset();
    const auto needed = creation.missing()["ids"].toStringList();
    if (std::any_of(needed.cbegin(), needed.cend(), [this](const QString &id) { return !approved.contains(id); })) return creation.reset();
    videos.removeAt(index);
    if (current > index) --current;
    // The open video goes first.
    if (started) release();
    else update();
    creation.start(needed);
    if (!item.switches) creation.subtitleChosen();
}

void SubtitleQueue::retry(const QString &video, const QString &language) {
    const auto index = find(video);
    if (index < 0 || index == current) return;
    auto choice = videos[index].choice;
    if (!language.isEmpty()) choice.language = language;
    auto &item = videos[index];
    const bool opened = item.opened, switches = item.switches;
    item = {item.file, choice};
    item.opened = opened;
    item.switches = switches;
    resume();
}

void SubtitleQueue::cancel(const QString &video) {
    const auto index = find(video);
    if (index < 0) return;
    if (index == current) finish(State::Stopped);
    else if (videos[index].state == State::Waiting) {
        videos[index].state = State::Stopped;
        update();
    }
}

void SubtitleQueue::stop() {
    for (auto &item : videos) if (item.state == State::Waiting) item.state = State::Stopped;
    obstacle.clear();
    lacking.clear();
    if (current >= 0) finish(State::Stopped);
    else update();
}

void SubtitleQueue::resume(const QStringList &models) {
    approved += models;
    obstacle.clear();
    lacking.clear();
    update();
    QMetaObject::invokeMethod(this, &SubtitleQueue::next, Qt::QueuedConnection);
}

void SubtitleQueue::next() {
    if (current >= 0 || !obstacle.isEmpty() || speech.busy() || translators.busy()) return;
    const auto waiting = std::find_if(videos.cbegin(), videos.cend(), [](const Item &item) { return item.state == State::Waiting; });
    if (waiting == videos.cend() || !turn.take(this)) return;
    current = waiting - videos.cbegin();
    videos[current].state = State::Working;
    update();
    const auto file = videos[current].file;
    asking.ask([file] { return QFileInfo(file).isFile() ? std::optional(PlaybackStore().load(file)) : std::nullopt; },
               [this, file](const std::optional<PlaybackRecord> &saved) {
        if (!saved) {
            finish(State::Failed, tr("Can’t find this video. Connect its drive, or check whether it was moved."));
            return;
        }
        record = *saved;
        VideoTracks::read(this, probe, asking, file, record, [this](const VideoTracks &found) { begin(found); });
    });
}

void SubtitleQueue::begin(const VideoTracks &found) {
    if (!found.hasVideo) { finish(State::Failed, tr("Player can’t read this video.")); return; }
    tracks = found;
    show();
    const auto choice = videos[current].choice;
    if (!choice.target.isEmpty()) set->creation.setTarget(choice.target);
    if (settled(set->creation, choice) || !set->creation.identify()) decide();
}

bool SubtitleQueue::settled(const SubtitleCreation &creation, const Choice &choice) {
    if (choice.source.isEmpty()) return creation.has(creation.target());
    return choice.source == "audio" || choice.source.contains(':') || !creation.textSource(choice.source).isEmpty();
}

SubtitleQueue::Plan SubtitleQueue::plan(SubtitleCreation &creation, const LocalTranscription &transcription, const Choice &choice) {
    if (!choice.target.isEmpty()) creation.setTarget(choice.target);
    const auto target = TranscriptionLanguage::name(creation.target());
    if (!creation.available() || (choice.source == "audio" && !transcription.available()))
        return {State::Failed, creation.available() ? tr("This video has no audio that Player can transcribe.")
                                                    : tr("This video has no audio or text subtitles to use.")};
    if (choice.source.isEmpty()) {
        if (creation.has(creation.target())) return {State::Skipped, tr("Already has %1 subtitles.").arg(target)};
        // Nobody knows which language unlabeled subtitles are in. The audio can be listened to.
        if (creation.language() == "auto" && transcription.available()) creation.setSource("audio");
    } else if (choice.source == "audio" || creation.offers(choice.source)) {
        creation.setSource(choice.source);
    } else if (choice.source.contains(':')) {
        return {State::Failed, tr("Can’t find the chosen subtitles any more.")};
    } else {
        const auto text = creation.textSource(choice.source);
        if (text.isEmpty())
            return {State::Skipped, tr("No %1 subtitles that Player can translate.").arg(TranscriptionLanguage::name(choice.source))};
        creation.setSource(text);
    }
    if (!choice.language.isEmpty()) creation.setLanguage(choice.language);
    if (!choice.model.isEmpty()) creation.chooseModel(choice.model);
    // That's what someone answered when the label and the text disagreed.
    if (!creation.transcribes() && creation.language() == creation.target())
        return {State::Skipped, tr("Already has %1 subtitles.").arg(target)};
    // Another source or language can rule out the target.
    if (!choice.target.isEmpty() && creation.target() != choice.target)
        return {State::Failed, tr("Player can’t create %1 subtitles for this video.").arg(target)};
    if (const auto issue = creation.issue(); !issue.isEmpty()) return {State::Failed, issue};
    return {};
}

void SubtitleQueue::decide() {
    const auto planned = plan(set->creation, set->transcription, videos[current].choice);
    if (planned.state != State::Waiting) { finish(planned.state, planned.note); return; }
    // Settings can have started a download meanwhile. The queue continues when it's done.
    if (speech.busy() || translators.busy()) { videos[current].state = State::Waiting; release(); return; }
    // Approval is for one download. A model that's removed later has to be asked about again.
    approved.removeIf([this](const QString &id) { return !(speech.find(id) ? speech : translators).resolve(id).path.isEmpty(); });
    const auto needed = set->creation.missing()["ids"].toStringList();
    for (const auto &id : needed) {
        if (approved.contains(id)) continue;
        pause(tr("A model file is missing. Try again to see what Player needs to download."));
        return;
    }
    if (cramped()) { pause(tr("There isn’t enough free disk space for the next video.")); return; }
    running = true;
    set->creation.start(needed);
}

bool SubtitleQueue::cramped() const {
    return set->creation.transcribes() && !LocalTranscription::fits(tracks.duration, setup.space(QDir::tempPath()));
}

void SubtitleQueue::show() { set->show(videos[current].file, tracks); }

bool SubtitleQueue::store(const QString &video, const GeneratedSubtitle &track, const PlaybackRecord &saved) {
    // The video can have been played since its record was loaded.
    const PlaybackStore playback;
    auto record = playback.latest(saved);
    record.rememberGenerated(track);
    return playback.save(video, record);
}

void SubtitleQueue::attach(const GeneratedSubtitle &track, const GeneratedSubtitle::Attached &done) {
    if (current < 0) return done(false);
    // A finished job can send its subtitles again to switch them on. The queue only saves them.
    if (track.path == kept) return done(true);
    struct Found {
        // Player opens it by its canonical path.
        QString file;
        PlaybackRecord saved, record;
        VideoTracks tracks;
    };
    asking.ask([track, file = videos[current].file, record = record, tracks = tracks]() mutable {
        if (!track.usable(file)) return Found{};
        record.rememberGenerated(track);
        tracks.add(track.path, file, record);
        const auto path = QFileInfo(file).canonicalFilePath();
        return Found{path, PlaybackStore().load(path), record, tracks};
    }, [this, track, done](const Found &found) {
        if (found.file.isEmpty() || !setup.keep(found.file, track, found.saved)) return done(false);
        kept = track.path;
        videos[current].result = track;
        record = found.record;
        tracks = found.tracks;
        show();
        done(true);
    });
}

void SubtitleQueue::settle() {
    if (!running || set->creation.busy()) return;
    running = false;
    if (made) {
        if (const auto worked = set->creation.worked(); worked > 0) {
            spent += worked;
            ++timed;
        }
        // Some lines can be worth checking.
        finish(State::Ready, set->translation.resultPath().isEmpty() ? set->transcription.status() : set->translation.status());
        return;
    }
    const auto error = set->creation.error();
    // The text turned out to be in the wanted language.
    if (set->translation.detected() == set->creation.target() && !set->creation.needsLanguage()) {
        finish(State::Skipped, tr("Already has %1 subtitles.").arg(TranscriptionLanguage::name(set->creation.target())));
        return;
    }
    if (!set->creation.missing()["ids"].toStringList().isEmpty())
        pause(error.isEmpty() ? tr("The model wasn’t downloaded.") : error);
    else if (cramped()) pause(tr("There isn’t enough free disk space to finish this video."));
    else {
        videos[current].needsLanguage = set->creation.needsLanguage();
        finish(State::Failed, error);
    }
}

void SubtitleQueue::finish(State state, const QString &note) {
    auto &item = videos[current];
    if (item.then && state != State::Stopped) {
        item = {item.file, *item.then};
        item.opened = true;
    } else {
        item.state = state;
        item.note = note;
        item.then.reset();
    }
    release();
}

void SubtitleQueue::pause(const QString &reason) {
    videos[current].state = State::Waiting;
    obstacle = reason;
    if (const auto files = set->creation.missing(); !files["ids"].toStringList().isEmpty()) lacking = files;
    release();
}

void SubtitleQueue::release() {
    running = made = false;
    kept.clear();
    current = -1;
    MediaExtraction::stop(probe);
    asking.drop();
    // This also stops a job that hasn't finished.
    set->clear();
    tracks = {};
    record = {};
    turn.leave(this);
    update();
}
