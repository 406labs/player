#pragma once

#import <Foundation/Foundation.h>

// Messages between Player and its media key helper, through a named port of the login session. A name goes
// away with its process, so nothing is left behind after a crash. There's no Qt in it, like in the helper.
// Nobody checks who sends one. Player's ad hoc signature doesn't say who made it, and what a message can do,
// any program of the same user can do without one. With a Developer ID signature, that check would be worth it.
class MediaKeyPort {
public:
    // Player and the helper can come from different versions for a moment, after an update. Hello and End
    // have to keep their numbers and meaning, so that Player can replace the helper of another version.
    enum Message : SInt32 {
        // Both: "process". The helper also: "file", the fileIdentity its program had when it started. Player
        // says it to find a helper and to see that it still answers, and the helper always answers with its own.
        Hello = 1,
        // The helper withdraws from macOS and ends.
        End = 2,
        // Player: "number", "now", what it plays, and "later", the paused video that the key continues once
        // Player is closed. Either can be missing. Both are NowPlaying states.
        State = 3,
        // Player is about to end. "later" is the same, with the place where the video stopped.
        Leaving = 4,
        // The helper: "action", a MediaCommand, and "value".
        Command = 5,
        // The helper has told macOS the state with this "number".
        Reported = 6,
    };
    using Handler = void (^)(Message message, NSDictionary *content);

    // The handler runs on the main thread. A message with a missing field, or one of the wrong type, never
    // reaches it.
    MediaKeyPort(NSString *name, Handler handler);
    ~MediaKeyPort();
    MediaKeyPort(const MediaKeyPort &) = delete;
    MediaKeyPort &operator=(const MediaKeyPort &) = delete;
    // False when another process listens under this name.
    bool listening() const { return port; }
    // False when nobody listens under this name. It hardly waits for a process that doesn't read its messages.
    static bool send(NSString *name, Message message, NSDictionary *content = @{});
    // Tells whether two paths, or one path at two times, are the same file. Empty when there's none.
    static NSString *fileIdentity(NSString *path);
    // False when one of them is missing, or both.
    static bool sameFile(NSString *path, NSString *other);

private:
    CFMessagePortRef port = nullptr;
};
