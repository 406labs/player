#pragma once

#include "../MediaCommand.h"
#include "MediaKeyPort.h"
#include <functional>
#include <memory>
#include <optional>

// Player's side of its media key helper (MediaKeyHolder.h). It starts the helper, finds one that still runs,
// and replaces one from another version. Until the helper answers, and whenever it's gone, Player reports to
// macOS by itself.
class MediaKeyLink {
public:
    struct Events {
        std::function<void(MediaCommand, double)> command;
        std::function<void()> changed;  // ready() has changed.
        std::function<void()> continueLast; // The key has opened Player.
    };
    // The helper's program, which doesn't exist in every build, and the name it listens under.
    MediaKeyLink(NSString *program, NSString *name, Events events);
    ~MediaKeyLink();
    // Also ends a helper that was left over from when the setting was on.
    void enable(bool on);
    bool ready() const { return helper; }
    // What Player plays, and what the key continues once Player is closed. Either can be nil.
    void report(NSDictionary *now, NSDictionary *later);

private:
    void received(MediaKeyPort::Message message, NSDictionary *content);
    void start();
    void watch(pid_t running);
    void unwatch();
    NSString *name, *program, *file;
    Events events;
    std::unique_ptr<MediaKeyPort> port;
    // The helper that has answered, or 0.
    pid_t helper = 0;
    dispatch_source_t ended = nil;
    std::optional<bool> enabled;
    int starts = 0;
};
