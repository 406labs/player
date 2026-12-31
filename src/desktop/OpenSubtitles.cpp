#include "OpenSubtitles.h"
#include "Playback.h"
#include <utility>

OpenSubtitles::OpenSubtitles(Playback &player, SubtitleQueue &queue, TranscriptionModels &speech, TranscriptionModels &translators,
                             SubtitleTurn &turn, const SubtitleWork::Programs &programs)
    : player(player), queue(queue), set(std::make_unique<SubtitleWork>(speech, translators, programs, SubtitleWork::Owner{&player.playbackRecord(),
          [&player](const GeneratedSubtitle &track, bool select, const auto &done) { player.attachGenerated(track, select, done); }, &turn})) {
    player.askToLeave = [this](const std::function<void()> &go) { return ask(go); };
    connect(&player, &Playback::mediaChanging, this, &OpenSubtitles::handOver);
    connect(&player, &Playback::tracksChanged, this, &OpenSubtitles::show);
    connect(&player, &Playback::mediaReady, this, &OpenSubtitles::show);
    connect(&player, &Playback::tracksRestored, this, [this] {
        restored = true;
        comeBack();
    });
    connect(&player, &Playback::subtitleChosen, this, [this] { set->creation.subtitleChosen(); });
    connect(&queue, &SubtitleQueue::listed, this, &OpenSubtitles::comeBack);
    follow();
}

OpenSubtitles::~OpenSubtitles() { player.askToLeave = {}; }

void OpenSubtitles::trade(const std::function<void()> &with) {
    const auto *before = set.get();
    with();
    if (set.get() == before) return;
    before->creation.disconnect(this);
    follow();
    emit traded();
    emit changed();
}

void OpenSubtitles::follow() {
    connect(&set->creation, &SubtitleCreation::changed, this, [this] {
        emit changed();
        if (!leave || set->creation.busy()) return;
        // It ended before there was an answer. Only a reason why it failed is worth staying for.
        QMetaObject::invokeMethod(this, [this] {
            if (leave && !set->creation.busy()) set->creation.error().isEmpty() ? keep() : stay();
        }, Qt::QueuedConnection);
    });
}

VideoTracks OpenSubtitles::tracks() const {
    return {player.hasVideo, player.duration, player.startTime(), player.audioTracks, player.subtitleTracks};
}

void OpenSubtitles::show() {
    set->show(player.mediaPath(), tracks());
    // A job can have been waiting for one of them.
    if (restored) comeBack();
}

bool OpenSubtitles::ask(const std::function<void()> &go) {
    if (!set->creation.busy()) return false;
    const bool asked = asking();
    leave = go;
    if (asked) return true;
    player.holdFrame();
    emit askingChanged();
    return true;
}

void OpenSubtitles::keep() {
    const auto go = std::exchange(leave, {});
    if (!go) return;
    emit askingChanged();
    go();
}

void OpenSubtitles::stop() {
    if (!leave) return;
    const auto go = std::exchange(leave, {});
    set->creation.cancel();
    emit askingChanged();
    go();
}

void OpenSubtitles::stay() {
    if (!std::exchange(leave, {})) return;
    player.releaseFrame();
    emit askingChanged();
}

void OpenSubtitles::handOver() {
    restored = false;
    // The video can also close by itself, as when a sleep timer ends. Nobody would answer then.
    const bool asked = bool(std::exchange(leave, {}));
    trade([this] { queue.takeOver(set, player.mediaPath(), tracks()); });
    set->clear();
    if (asked) emit askingChanged();
}

void OpenSubtitles::comeBack() {
    // The player can be in the middle of loading what the job has just made.
    if (!restored || std::exchange(returning, true)) return;
    QMetaObject::invokeMethod(this, [this] {
        returning = false;
        if (restored) trade([this] { queue.giveBack(set, player.mediaPath(), tracks()); });
    }, Qt::QueuedConnection);
}
