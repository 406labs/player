#include "DesktopMedia.h"
#include <QDebug>
#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

int main() {
    DesktopMediaState state;
    CHECK(!state.inhibitSleep() && !state.accepts(MediaCommand::Toggle));
    state.loaded = true;
    CHECK(!state.inhibitSleep() && !state.accepts(MediaCommand::Seek));
    state.video = true;
    state.duration = 30;
    state.position = 8;
    CHECK(state.inhibitSleep() && state.accepts(MediaCommand::Seek));
    CHECK(state.accepts(MediaCommand::Pause) && !state.accepts(MediaCommand::Play));
    CHECK(!state.accepts(MediaCommand::Previous) && !state.accepts(MediaCommand::Next));
    DesktopMediaState updated = state;
    updated.position = 10;
    CHECK(state.sameMetadata(updated) && !state.jumped(updated.position, 2.01));
    CHECK(state.jumped(22, 2) && state.jumped(0, 2));
    updated.rate = .98;
    CHECK(!state.sameMetadata(updated) && !updated.jumped(10 + .98 * 30, 30) && updated.jumped(40, 30));
    updated.rate = 1;
    QImage still(4, 3, QImage::Format_RGB32);
    still.fill(Qt::red);
    updated.artwork = still;
    CHECK(!state.sameMetadata(updated));
    updated.artwork = {};
    CHECK(state.sameMetadata(updated));
    updated.next = true;
    CHECK(!state.sameMetadata(updated) && updated.accepts(MediaCommand::Next));
    updated.paused = true;
    CHECK(!updated.inhibitSleep() && updated.accepts(MediaCommand::Play));
    CHECK(!updated.accepts(MediaCommand::Pause) && !updated.jumped(10, 30));
    CHECK(updated.jumped(10.04, 30));
    updated.loaded = false;
    CHECK(!updated.inhibitSleep() && !updated.accepts(MediaCommand::Next));

    // In History, Play/Pause can continue the last video. Nothing else has anything to act on.
    DesktopMediaState history;
    history.paused = history.video = true;
    CHECK(!history.playable() && !history.accepts(MediaCommand::Play) && !history.accepts(MediaCommand::Toggle));
    DesktopMediaState waiting = history;
    waiting.resumable = true;
    CHECK(waiting.playable() && !waiting.sameMetadata(history) && !waiting.inhibitSleep());
    CHECK(waiting.accepts(MediaCommand::Play) && waiting.accepts(MediaCommand::Toggle));
    for (auto action : {MediaCommand::Pause, MediaCommand::Previous, MediaCommand::Next, MediaCommand::Seek,
                        MediaCommand::Skip, MediaCommand::Rate}) CHECK(!waiting.accepts(action));
    CHECK(state.playable());
    // Two videos can share a title. Opening the one that waits starts a new track as well.
    waiting.path = "/a/Episode 1.mkv";
    DesktopMediaState other = waiting, opened = waiting;
    CHECK(other.sameTrack(waiting) && other.sameMetadata(waiting));
    other.path = "/b/Episode 1.mkv";
    CHECK(!other.sameTrack(waiting) && !other.sameMetadata(waiting));
    opened.loaded = true;
    opened.resumable = false;
    CHECK(!opened.sameTrack(waiting));
    // What the key does once Player is closed is part of it too.
    other = opened;
    other.continues = true;
    CHECK(other.sameTrack(opened) && !other.sameMetadata(opened));
    opened = other;
    other.lastVideo = "Episode 1";
    CHECK(other.sameTrack(opened) && !other.sameMetadata(opened));
}
