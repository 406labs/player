// Player's media key helper, PlayerMediaKey.app inside Player. MediaKeyHolder.h tells what it's for. It's small
// because it waits while Player is closed: no Qt, and no AppKit of its own.
#include "MediaKeyHolder.h"
#include "NowPlaying.h"
#include <crt_externs.h>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <spawn.h>

// macOS opens an app, or brings it to the front, without asking this process for anything else. That program
// ends right away, so what it needs doesn't stay in memory. The video continues only in the Player that this
// opens, so nothing is left of the key if that fails.
static void openPlayer(NSString *app, bool continues) {
    posix_spawnattr_t options;
    posix_spawnattr_init(&options);
    sigset_t defaults;
    sigfillset(&defaults);
    posix_spawnattr_setsigdefault(&options, &defaults);
    posix_spawnattr_setflags(&options, POSIX_SPAWN_SETSIGDEF);
    const char *arguments[] = {"open", "-a", app.fileSystemRepresentation, continues ? "--args" : nullptr, "--continue-last", nullptr};
    pid_t child;
    if (const int error = posix_spawn(&child, "/usr/bin/open", nullptr, &options, const_cast<char **>(arguments), *_NSGetEnviron()))
        NSLog(@"Could not open Player: %s", strerror(error));
    posix_spawnattr_destroy(&options);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        NSBundle *bundle = NSBundle.mainBundle;
        // Player.app/Contents/Helpers/PlayerMediaKey.app
        NSString *app = bundle.bundlePath;
        for (int i = 0; i < 3; ++i) app = app.stringByDeletingLastPathComponent;
        // Anything else that opens the helper, such as Finder, means Player.
        if (argc < 3 || std::strcmp(argv[1], "--hold")) {
            openPlayer(app, false);
            return 0;
        }
        // Nobody asks how "open" ended.
        signal(SIGCHLD, SIG_IGN);
        static MediaKeyHolder *holder;
        static NowPlaying playing([](MediaCommand action) -> RemoteCommandHandler {
            return ^(double value) {
                dispatch_async(dispatch_get_main_queue(), ^{ holder->key(action, value); });
            };
        });
        holder = new MediaKeyHolder(bundle.bundleIdentifier, bundle.executablePath, app, {
            [](NSDictionary *state) { playing.report(state); },
            [app](bool continues) { openPlayer(app, continues); },
            [] { exit(0); },
        });
        holder->run(std::atoi(argv[2]));
    }
    return 0;
}
