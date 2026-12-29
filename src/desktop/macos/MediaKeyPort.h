#pragma once

#import <Foundation/Foundation.h>

// Messages between Player and its media key helper, through a named port of the login session. A name goes
// away with its process, so nothing is left behind after a crash. There's no Qt in it, like in the helper.
class MediaKeyPort {
public:
    // Player and the helper can come from different versions for a moment, after an update. Hello and End
    // have to keep their numbers and meaning, so that Player can replace the helper of another version.
    enum Message : SInt32 {
        // Player: "process". The helper: "process", "file" (fileIdentity of its program) and "continue", which
        // is true if the key opened Player.
        Hello = 1,
        // The helper withdraws from macOS and ends.
        End = 2,
        // Player: "now", what it plays, and "later", what the key continues once Player is closed. Either can
        // be missing. Both are NowPlaying states.
        State = 3,
        // Player is about to end.
        Leaving = 4,
        // The helper: "action", a MediaCommand, and "value".
        Command = 5,
    };
    using Handler = void (^)(Message message, NSDictionary *content);

    // The handler runs on the main thread.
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

private:
    CFMessagePortRef port = nullptr;
};
