#pragma once

#include "../MediaCommand.h"
#include <functional>
#include <vector>
#import <Foundation/Foundation.h>

@class MPRemoteCommand;

using RemoteCommandHandler = void (^)(double value);

// What macOS shows as playing, and the media keys it sends back. Player uses this itself, or its media key
// helper does in Player's place (MediaKeyHolder.h). The helper links this file, so there's no Qt in it.
class NowPlaying {
public:
    explicit NowPlaying(const std::function<RemoteCommandHandler(MediaCommand)> &handler);
    ~NowPlaying();
    // A property list, so Player can send it to the helper: title, video, paused, duration, position, rate,
    // previous, next and seek. Nil when there's nothing to play.
    void report(NSDictionary *state);

private:
    struct Target { MPRemoteCommand *command; id token; };
    std::vector<Target> targets;
    bool active = false;
};
