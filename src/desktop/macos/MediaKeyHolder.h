#pragma once

#include "../MediaCommand.h"
#include "MediaKeyPort.h"
#include <functional>
#include <memory>

// Runs in Player's media key helper, so that the Play/Pause key can open Player again.
//
// macOS gives the key to the app that played last, for as long as that app runs. So the helper tells macOS
// what Player plays from the start, in Player's place, and stays when Player quits. It only passes on what
// Player reports, and never says that something plays when nothing does.
//
// It lives as long as its process.
class MediaKeyHolder {
public:
    struct System {
        std::function<void(NSDictionary *)> report; // A NowPlaying state, or nil.
        std::function<void(bool)> open;             // Opens Player, and continues the last video if asked to.
        std::function<void()> end;
    };
    // The helper listens under this name, and Player under the same one with ".player".
    MediaKeyHolder(NSString *name, NSString *program, NSString *app, System system);
    // Takes the process of the Player that wants it. Returns when there's nothing to do: another helper runs, or
    // that Player has quit or doesn't want one any more.
    void run(pid_t player);
    void key(MediaCommand action, double value);

private:
    bool start(pid_t running);
    void takeEvents();
    void received(MediaKeyPort::Message message, NSDictionary *content);
    bool hello();
    void adopt(pid_t player);
    void closed();
    void watchApp();
    NSString *name, *player, *file, *app;
    System system;
    std::unique_ptr<MediaKeyPort> port;
    NSDictionary *later = nil;
    // The running Player, or 0.
    pid_t process = 0;
    bool leaving = false;
    dispatch_source_t ended = nil, moved = nil;
    // When the key was pressed while Player was quitting, in seconds since the Mac started, or 0.
    double pressed = 0;
};
