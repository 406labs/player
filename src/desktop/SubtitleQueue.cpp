#include "SubtitleQueue.h"
#include "MediaExtraction.h"
#include "TranscriptionLanguage.h"
#include <QDir>
#include <QStorageInfo>

namespace {
qint64 freeSpace(const QString &folder) {
    const QStorageInfo storage(folder);
    return storage.isValid() ? storage.bytesAvailable() : -1;
}
}

SubtitleQueue::SubtitleQueue(TranscriptionModels &speech, TranscriptionModels &translators, SubtitleTurn &turn, Setup choices)
    : speech(speech), translators(translators), turn(turn),
      setup{choices.keep ? choices.keep : Keep(store), choices.space ? choices.space : Space(freeSpace), choices.whisper,
            choices.translator, choices.transcriptions, choices.translations, choices.detector},
      transcription(speech, record, [this](const GeneratedSubtitle &track, bool) { return attach(track); }, setup.whisper, setup.transcriptions),
      translation(translators, record, [this](const GeneratedSubtitle &track, bool) { return attach(track); }, setup.translator, setup.translations, setup.detector),
      creation(transcription, translation, speech, translators) {
    connect(&creation, &SubtitleCreation::created, this, [this] { made = true; });
    connect(&creation, &SubtitleCreation::identified, this, [this] { if (current >= 0 && !running) decide(); });
    connect(&creation, &SubtitleCreation::changed, this, [this] {
        if (!running) return;
        // The job says that it's done before it says whether there's a result.
        if (!creation.busy()) QMetaObject::invokeMethod(this, &SubtitleQueue::settle, Qt::QueuedConnection);
        emit changed();
    });
    // A video opened by the user goes first, and so do downloads started in Settings.
    connect(&turn, &SubtitleTurn::freed, this, &SubtitleQueue::next, Qt::QueuedConnection);
    for (auto *models : {&speech, &translators}) connect(models, &TranscriptionModels::changed, this, &SubtitleQueue::next, Qt::QueuedConnection);
    connect(qApp, &QCoreApplication::aboutToQuit, this, &SubtitleQueue::stop);
}

SubtitleQueue::~SubtitleQueue() {
    running = false;
    MediaExtraction::stop(probe);
}

qsizetype SubtitleQueue::find(const QString &video) const {
    const QFileInfo wanted(video);
    for (qsizetype i = 0; i < videos.size(); ++i) if (QFileInfo(videos[i].file) == wanted) return i;
    return -1;
}

bool SubtitleQueue::active() const {
    return std::any_of(videos.cbegin(), videos.cend(), [](const Item &item) {
        return item.state == State::Waiting || item.state == State::Working;
    });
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

void SubtitleQueue::retry(const QString &video, const QString &language) {
    const auto index = find(video);
    if (index < 0 || index == current) return;
    auto choice = videos[index].choice;
    if (!language.isEmpty()) choice.language = language;
    videos[index] = {videos[index].file, choice};
    resume();
}

void SubtitleQueue::cancel(const QString &video) {
    const auto index = find(video);
    if (index < 0) return;
    if (index == current) finish(State::Stopped);
    else if (videos[index].state == State::Waiting) {
        videos[index].state = State::Stopped;
        emit changed();
    }
}

void SubtitleQueue::stop() {
    for (auto &item : videos) if (item.state == State::Waiting) item.state = State::Stopped;
    obstacle.clear();
    if (current >= 0) finish(State::Stopped);
    else emit changed();
}

void SubtitleQueue::resume(const QStringList &models) {
    approved += models;
    obstacle.clear();
    emit changed();
    QMetaObject::invokeMethod(this, &SubtitleQueue::next, Qt::QueuedConnection);
}

void SubtitleQueue::next() {
    if (current >= 0 || !obstacle.isEmpty() || speech.busy() || translators.busy()) return;
    const auto waiting = std::find_if(videos.cbegin(), videos.cend(), [](const Item &item) { return item.state == State::Waiting; });
    if (waiting == videos.cend() || !turn.take(this)) return;
    current = waiting - videos.cbegin();
    videos[current].state = State::Working;
    const auto file = videos[current].file;
    if (!QFileInfo(file).isFile()) {
        finish(State::Failed, tr("Can’t find this video. Connect its drive, or check whether it was moved."));
        return;
    }
    record = PlaybackStore().load(file);
    emit changed();
    VideoTracks::read(this, probe, file, record, [this](const VideoTracks &found) { begin(found); });
}

void SubtitleQueue::begin(const VideoTracks &found) {
    if (!found.hasVideo) { finish(State::Failed, tr("Player can’t read this video.")); return; }
    tracks = found;
    show();
    const auto choice = videos[current].choice;
    if (!choice.target.isEmpty()) creation.setTarget(choice.target);
    // Reading the text takes a while, so only when it can make a difference.
    const bool settled = choice.source == "audio" || (choice.source.isEmpty() && creation.has(creation.target()));
    if (settled || !creation.identify()) decide();
}

void SubtitleQueue::decide() {
    const auto choice = videos[current].choice;
    const auto target = TranscriptionLanguage::name(creation.target());
    if (!creation.available() || (choice.source == "audio" && !transcription.available())) {
        finish(State::Failed, creation.available() ? tr("This video has no audio that Player can transcribe.")
                                                   : tr("This video has no audio or text subtitles to use."));
        return;
    }
    if (choice.source.isEmpty()) {
        if (creation.has(creation.target())) { finish(State::Skipped, tr("Already has %1 subtitles.").arg(target)); return; }
        // Nobody knows which language unlabeled subtitles are in. The audio can be listened to.
        if (creation.language() == "auto" && transcription.available()) creation.setSource("audio");
    } else if (choice.source == "audio") {
        creation.setSource(choice.source);
    } else {
        const auto text = creation.textSource(choice.source);
        if (text.isEmpty()) {
            finish(State::Skipped, tr("No %1 subtitles that Player can translate.").arg(TranscriptionLanguage::name(choice.source)));
            return;
        }
        creation.setSource(text);
    }
    if (!choice.language.isEmpty()) creation.setLanguage(choice.language);
    if (!choice.model.isEmpty()) creation.chooseModel(choice.model);
    // That's what someone answered when the label and the text disagreed.
    if (!creation.transcribes() && creation.language() == creation.target()) {
        finish(State::Skipped, tr("Already has %1 subtitles.").arg(target));
        return;
    }
    // Another source or language can rule out the target.
    if (!choice.target.isEmpty() && creation.target() != choice.target) {
        finish(State::Failed, tr("Player can’t create %1 subtitles for this video.").arg(target));
        return;
    }
    if (const auto issue = creation.issue(); !issue.isEmpty()) { finish(State::Failed, issue); return; }
    // Settings can have started a download meanwhile. The queue continues when it's done.
    if (speech.busy() || translators.busy()) { videos[current].state = State::Waiting; release(); return; }
    // Approval is for one download. A model that's removed later has to be asked about again.
    approved.removeIf([this](const QString &id) { return !(speech.find(id) ? speech : translators).resolve(id).path.isEmpty(); });
    const auto needed = creation.missing()["ids"].toStringList();
    for (const auto &id : needed) {
        if (approved.contains(id)) continue;
        pause(tr("A model file is missing. Try again to see what Player needs to download."));
        return;
    }
    if (cramped()) { pause(tr("There isn’t enough free disk space for the next video.")); return; }
    running = true;
    creation.start(needed);
}

bool SubtitleQueue::cramped() const {
    return creation.transcribes() && !LocalTranscription::fits(tracks.duration, setup.space(QDir::tempPath()));
}

void SubtitleQueue::show() {
    const auto &file = videos[current].file;
    translation.setSource(file, tracks.subtitles);
    transcription.setSource(file, tracks.hasVideo, tracks.duration, tracks.audio, tracks.start);
    creation.setMedia(file, tracks.hasVideo, tracks.audio, tracks.subtitles);
}

bool SubtitleQueue::store(const QString &video, const GeneratedSubtitle &track) {
    const PlaybackStore playback;
    auto record = playback.load(video);
    record.rememberGenerated(track);
    return playback.save(video, record);
}

bool SubtitleQueue::attach(const GeneratedSubtitle &track) {
    if (current < 0) return false;
    // A finished job can send its subtitles again to switch them on. The queue only saves them.
    if (track.path == kept) return true;
    const auto &file = videos[current].file;
    if (!track.current(file) || track.read(track.path).isEmpty() || !setup.keep(file, track)) return false;
    kept = track.path;
    record.rememberGenerated(track);
    tracks.add(track.path, file, record);
    show();
    return true;
}

void SubtitleQueue::settle() {
    if (!running || creation.busy()) return;
    running = false;
    if (made) {
        // Some lines can be worth checking.
        finish(State::Ready, translation.resultPath().isEmpty() ? transcription.status() : translation.status());
        return;
    }
    const auto error = creation.error();
    // The text turned out to be in the wanted language.
    if (translation.detected() == creation.target() && !creation.needsLanguage()) {
        finish(State::Skipped, tr("Already has %1 subtitles.").arg(TranscriptionLanguage::name(creation.target())));
        return;
    }
    if (!creation.missing()["ids"].toStringList().isEmpty())
        pause(error.isEmpty() ? tr("The model wasn’t downloaded.") : error);
    else if (cramped()) pause(tr("There isn’t enough free disk space to finish this video."));
    else {
        videos[current].needsLanguage = creation.needsLanguage();
        finish(State::Failed, error);
    }
}

void SubtitleQueue::finish(State state, const QString &note) {
    videos[current].state = state;
    videos[current].note = note;
    release();
}

void SubtitleQueue::pause(const QString &reason) {
    videos[current].state = State::Waiting;
    obstacle = reason;
    release();
}

void SubtitleQueue::release() {
    running = made = false;
    kept.clear();
    current = -1;
    MediaExtraction::stop(probe);
    // This also stops a job that hasn't finished.
    creation.setMedia({}, false, {}, {});
    transcription.clear();
    translation.clear();
    tracks = {};
    record = {};
    turn.leave(this);
    emit changed();
}
