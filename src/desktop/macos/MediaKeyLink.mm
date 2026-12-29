#include "MediaKeyLink.h"
#include "SpawnedProcess.h"
#include <QDebug>
#include <sys/wait.h>
#include <unistd.h>

MediaKeyLink::MediaKeyLink(NSString *program, NSString *name, Events events)
    : name(name), program(program), file(MediaKeyPort::fileIdentity(program)), events(std::move(events)) {}

MediaKeyLink::~MediaKeyLink() {
    if (helper) MediaKeyPort::send(name, MediaKeyPort::Leaving);
    unwatch();
}

void MediaKeyLink::enable(bool on) {
    if (enabled == on || !file.length) return;
    enabled = on;
    if (!on) {
        MediaKeyPort::send(name, MediaKeyPort::End);
        unwatch();
        helper = 0;
        starts = 0;
        port.reset();
        return;
    }
    port = std::make_unique<MediaKeyPort>([name stringByAppendingString:@".player"],
        ^(MediaKeyPort::Message message, NSDictionary *content) { received(message, content); });
    // Another Player has the helper.
    if (!port->listening()) return;
    if (!MediaKeyPort::send(name, MediaKeyPort::Hello, @{@"process": @(getpid())})) start();
}

void MediaKeyLink::report(NSDictionary *now, NSDictionary *later) {
    NSMutableDictionary *content = [NSMutableDictionary dictionary];
    content[@"now"] = now;
    content[@"later"] = later;
    MediaKeyPort::send(name, MediaKeyPort::State, content);
}

void MediaKeyLink::received(MediaKeyPort::Message message, NSDictionary *content) {
    if (message == MediaKeyPort::Command)
        return events.command(MediaCommand([content[@"action"] intValue]), [content[@"value"] doubleValue]);
    if (message != MediaKeyPort::Hello) return;
    const pid_t running = [content[@"process"] intValue];
    if (running <= 0) return;
    watch(running);
    // Player was updated or built again since this helper started. Its end starts the new one.
    if (![content[@"file"] isEqual:file]) MediaKeyPort::send(name, MediaKeyPort::End);
    else if (helper != running) {
        helper = running;
        events.changed();
    }
    if ([content[@"continue"] boolValue]) events.continueLast();
}

void MediaKeyLink::start() {
    // One that keeps failing isn't worth another try.
    if (++starts > 3) return;
    // It's a program of its own to macOS, not a part of Player, and stays when Player quits. It also mustn't
    // keep the folder that Player was started from, which can be on a drive.
    const pid_t child = SpawnedProcess::start(QStringLiteral("/usr/bin/env"), {"-u", "__CFBundleIdentifier", "-u", "XPC_SERVICE_NAME",
        "-u", "XPC_FLAGS", QString::fromNSString(program), "--hold"}, -1, -1, -1, QStringLiteral("/"), true);
    if (child < 0) {
        qWarning("Could not start the media key helper");
        return;
    }
    auto finished = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, child, DISPATCH_PROC_EXIT, dispatch_get_main_queue());
    dispatch_source_set_event_handler(finished, ^{
        waitpid(child, nullptr, 0);
        dispatch_source_cancel(finished);
    });
    dispatch_resume(finished);
}

void MediaKeyLink::watch(pid_t running) {
    unwatch();
    ended = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, running, DISPATCH_PROC_EXIT, dispatch_get_main_queue());
    dispatch_source_set_event_handler(ended, ^{
        unwatch();
        if (helper) {
            helper = 0;
            events.changed();
        }
        start();
    });
    dispatch_resume(ended);
}

void MediaKeyLink::unwatch() {
    if (ended) dispatch_source_cancel(ended);
    ended = nil;
}
