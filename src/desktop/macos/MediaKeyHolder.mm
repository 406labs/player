#include "MediaKeyHolder.h"
#import <ApplicationServices/ApplicationServices.h>
#include <fcntl.h>
#include <libproc.h>
#include <time.h>
#include <unistd.h>

static double uptime() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }

static bool runs(pid_t process) {
    char path[PROC_PIDPATHINFO_MAXSIZE];
    return proc_pidpath(process, path, sizeof path) > 0;
}

// An update can put another program at the same path while this one runs, so it looks at its own right away.
MediaKeyHolder::MediaKeyHolder(NSString *name, NSString *program, NSString *app, System system)
    : name(name), player([name stringByAppendingString:@".player"]), file(MediaKeyPort::fileIdentity(program)), app(app), system(std::move(system)) {}

void MediaKeyHolder::run(pid_t running) {
    @autoreleasepool {
        if (!start(running)) return;
        takeEvents();
    }
    // Without AppKit, nothing else frees what a message or a key leaves behind.
    for (;;) @autoreleasepool {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1e10, true);
    }
}

bool MediaKeyHolder::start(pid_t running) {
    port = std::make_unique<MediaKeyPort>(name, ^(MediaKeyPort::Message message, NSDictionary *content) { received(message, content); });
    // Player closes its port before it says that the helper should end. So either there's no answer here, or
    // the port above is open in time to hear it.
    if (!port->listening() || !hello()) return false;
    adopt(running);
    watchApp();
    return true;
}

// The helper is an app of its own that runs, so macOS doesn't start another one for a click on what's playing
// in Control Center. It asks this one to open again, and that means Player. AppKit would take care of these
// events, but it needs much more memory.
void MediaKeyHolder::takeEvents() {
    const auto reopen = NewAEEventHandlerUPP([](const AppleEvent *, AppleEvent *, SRefCon holder) -> OSErr {
        static_cast<MediaKeyHolder *>(holder)->system.open(false);
        return noErr;
    });
    // Such as when logging out.
    const auto quit = NewAEEventHandlerUPP([](const AppleEvent *, AppleEvent *, SRefCon holder) -> OSErr {
        static_cast<MediaKeyHolder *>(holder)->received(MediaKeyPort::End, nil);
        return noErr;
    });
    OSStatus failed = AEInstallEventHandler(kCoreEventClass, kAEReopenApplication, reopen, this, false);
    if (!failed) failed = AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, quit, this, false);
    CFMachPortRef events = CFMachPortCreateWithPort(nullptr, AEGetRegisteredMachPort(), [](CFMachPortRef, void *message, CFIndex, void *) {
        AEProcessMessage(static_cast<mach_msg_header_t *>(message));
    }, nullptr, nullptr);
    if (CFRunLoopSourceRef source = events ? CFMachPortCreateRunLoopSource(nullptr, events, 0) : nullptr) {
        CFRunLoopAddSource(CFRunLoopGetMain(), source, kCFRunLoopCommonModes);
        CFRelease(source);
    } else {
        failed = procNotFound;
    }
    // The keys work without them.
    if (failed) NSLog(@"The media key helper gets no events from macOS: %d", int(failed));
    // To macOS, the helper is only starting until it says which kind of app it is.
    ProcessSerialNumber own{0, kCurrentProcess};
    TransformProcessType(&own, kProcessTransformToUIElementApplication);
}

void MediaKeyHolder::key(MediaCommand action, double value) {
    if (process && !leaving && MediaKeyPort::send(player, MediaKeyPort::Command, @{@"action": @(int(action)), @"value": @(value)})) return;
    // No other key starts a video.
    if (action != MediaCommand::Play && action != MediaCommand::Toggle) return;
    // A Player that is still quitting would only come to the front. closed() opens it again.
    if (leaving) pressed = uptime();
    else system.open(true);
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
    // Player's last messages can arrive after it has ended. They'd say that it still plays, or let the key wait
    // for an end that has already been.
    case MediaKeyPort::State:
        // A helper that takes long to start can get its first answer from another Player than the one that opened it.
        if (const pid_t sender = [content[@"process"] intValue]; sender != process) {
            if (!runs(sender)) break;
            adopt(sender);
        }
        later = content[@"later"];
        if (!leaving) system.report(content[@"now"]);
        MediaKeyPort::send(player, MediaKeyPort::Reported, @{@"number": content[@"number"]});
        break;
    case MediaKeyPort::Leaving:
        if (!process) break;
        leaving = true;
        later = content[@"later"];
        system.report(later);
        break;
    case MediaKeyPort::Command:
    case MediaKeyPort::Reported: break;
    }
}

bool MediaKeyHolder::hello() {
    return MediaKeyPort::send(player, MediaKeyPort::Hello, @{@"process": @(getpid()), @"file": file});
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
    // When quitting takes longer, nobody expects Player to come back any more.
    const bool again = pressed > 0 && uptime() - pressed < 10;
    pressed = 0;
    system.report(later);
    if (!later) system.end();
    else if (again) system.open(true);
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
