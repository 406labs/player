#pragma once

#include "../MediaCommand.h"
#include "MediaKeyPort.h"
#include <functional>
#include <memory>
#include <optional>

// Player's side of its media key helper (MediaKeyHolder.h), which decides who tells macOS what plays. It
// starts the helper, finds one that still runs, and replaces one from another version. Until the helper has
// told macOS, and whenever it's gone or doesn't answer, Player does that by itself.
class MediaKeyLink {
public:
    struct Events {
        std::function<void(MediaCommand, double)> command;
        // What Player plays at this moment as a NowPlaying state, or nil.
        std::function<NSDictionary *()> now;
        // What the key continues once Player is closed, or nil.
        std::function<NSDictionary *()> later;
        // Tells macOS by itself. Nil when the helper does, or when nothing plays.
        std::function<void(NSDictionary *)> report;
    };
    // The helper's program, which doesn't exist in every build, and the name it listens under. That's also the
    // identifier of the app it's in.
    MediaKeyLink(NSString *program, NSString *name, Events events);
    ~MediaKeyLink();
    // What plays has changed, or the setting, or what the key continues once Player is closed. A file is open
    // while it plays or is paused, but not in History. With the setting off, this also ends a helper that was
    // left over.
    void publish(bool on, bool open);

private:
    void received(MediaKeyPort::Message message, NSDictionary *content);
    void report();
    void connect();
    void disconnect();
    void endLeft();
    void look();
    void start();
    void watch(pid_t running);
    void unwatch();
    void check();
    void checkIn(int seconds);
    void answered();
    void lost();
    NSString *name, *program, *file;
    Events events;
    std::unique_ptr<MediaKeyPort> port;
    std::optional<bool> enabled;
    // The helper that runs, or 0.
    pid_t process = 0;
    dispatch_source_t ended = nil, timer = nil;
    int starts = 0, unanswered = 0;
    // The last state the helper got, and whether macOS doesn't have it yet.
    int number = 0;
    bool waiting = false;
    bool open = false;
    // The helper answers. It's told what plays, so that it can take over. It has done so.
    bool answers = false, offered = false, held = false;
    // macOS has heard from Player itself that something plays.
    bool played = false;
};
