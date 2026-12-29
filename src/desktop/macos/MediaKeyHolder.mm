#include "MediaKeyHolder.h"
#include <fcntl.h>
#include <time.h>
#include <unistd.h>

static double uptime() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }

MediaKeyHolder::MediaKeyHolder(NSString *name, NSString *program, NSString *app, System system)
    : name(name), player([name stringByAppendingString:@".player"]), program(program), app(app), system(std::move(system)) {}

bool MediaKeyHolder::start() {
    // Player starts the helper. Without Player and a video to continue, there's nothing to hold.
    if (getppid() == 1) return false;
    port = std::make_unique<MediaKeyPort>(name, ^(MediaKeyPort::Message message, NSDictionary *content) { received(message, content); });
    if (!port->listening()) return false;
    adopt(getppid());
    watchApp();
    hello();
    return true;
}

// Player has a minute to open and ask. After that, it's not what the press was for.
bool MediaKeyHolder::asked() const { return pressed > 0 && uptime() - pressed < 60; }

void MediaKeyHolder::key(MediaCommand action, double value) {
    if (process && !leaving && MediaKeyPort::send(player, MediaKeyPort::Command, @{@"action": @(int(action)), @"value": @(value)})) return;
    pressed = uptime();
    // A Player that is still quitting would only come to the front. closed() opens it again.
    if (!leaving) system.open();
}

void MediaKeyHolder::received(MediaKeyPort::Message message, NSDictionary *content) {
    switch (message) {
    case MediaKeyPort::Hello:
        adopt([content[@"process"] intValue]);
        hello();
        break;
    case MediaKeyPort::End:
        system.report(nil);
        system.end();
        break;
    case MediaKeyPort::State:
        now = content[@"now"];
        later = content[@"later"];
        if (!leaving) system.report(now);
        break;
    case MediaKeyPort::Leaving:
        leaving = true;
        system.report(later);
        break;
    case MediaKeyPort::Command: break;
    }
}

void MediaKeyHolder::hello() {
    const bool heard = MediaKeyPort::send(player, MediaKeyPort::Hello, @{@"process": @(getpid()),
        @"file": MediaKeyPort::fileIdentity(program), @"continue": @(asked())});
    if (heard) pressed = 0;
}

void MediaKeyHolder::adopt(pid_t running) {
    if (running <= 0 || running == process) return;
    if (ended) dispatch_source_cancel(ended);
    process = running;
    leaving = false;
    ended = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, running, DISPATCH_PROC_EXIT, dispatch_get_main_queue());
    dispatch_source_set_event_handler(ended, ^{ if (process == running) closed(); });
    dispatch_resume(ended);
}

// Player has quit or crashed.
void MediaKeyHolder::closed() {
    dispatch_source_cancel(ended);
    ended = nil;
    process = 0;
    leaving = false;
    now = nil;
    system.report(later);
    if (asked()) system.open();
    else if (!later) system.end();
}

// Ends when Player is deleted or moved, such as to the Trash. An update puts another Player at the same
// place a moment later, and the helper stays until that one replaces it.
void MediaKeyHolder::watchApp() {
    const int file = open(app.fileSystemRepresentation, O_EVTONLY | O_CLOEXEC);
    if (file < 0) {
        system.report(nil);
        return system.end();
    }
    moved = dispatch_source_create(DISPATCH_SOURCE_TYPE_VNODE, file, DISPATCH_VNODE_DELETE | DISPATCH_VNODE_RENAME | DISPATCH_VNODE_REVOKE,
                                   dispatch_get_main_queue());
    dispatch_source_set_cancel_handler(moved, ^{ close(file); });
    dispatch_source_set_event_handler(moved, ^{
        dispatch_source_cancel(moved);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ watchApp(); });
    });
    dispatch_resume(moved);
}
