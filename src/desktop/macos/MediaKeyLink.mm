#include "MediaKeyLink.h"
#include "SpawnedProcess.h"
#include <QDebug>
#include <csignal>
#include <libproc.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>

// Ends a helper that hangs. Its number can belong to another program by now.
static void end(pid_t process, NSString *program) {
    char path[PROC_PIDPATHINFO_MAXSIZE];
    if (proc_pidpath(process, path, sizeof path) > 0 && [MediaKeyPort::fileIdentity(@(path)) isEqual:MediaKeyPort::fileIdentity(program)])
        kill(process, SIGKILL);
}

MediaKeyLink::MediaKeyLink(NSString *program, NSString *name, Events events)
    : name(name), program(program), file(MediaKeyPort::fileIdentity(program)), events(std::move(events)) {}

MediaKeyLink::~MediaKeyLink() {
    if (answers) MediaKeyPort::send(name, MediaKeyPort::Leaving);
    unwatch();
    if (timer) dispatch_source_cancel(timer);
}

void MediaKeyLink::publish(bool on, bool isOpen, NSDictionary *next) {
    const bool changed = enabled != on;
    enabled = on;
    open = isOpen;
    later = next;
    // Turning the setting off ends the helper, so Player reports by itself first.
    report();
    if (!changed || !file.length) return;
    if (on) connect();
    else disconnect();
}

// macOS gives the keys to the app that says it plays. Once Player has said so itself, the helper can only
// take them over while something plays. A paused video would lose them.
void MediaKeyLink::report() {
    NSDictionary *now = events.now();
    const bool playing = now && ![now[@"paused"] boolValue];
    offered = answers && enabled == true && (playing || !played);
    if (!offered) held = false;
    if (answers) {
        NSMutableDictionary *content = [NSMutableDictionary dictionaryWithObject:@(++number) forKey:@"number"];
        if (offered) content[@"now"] = now;
        content[@"later"] = later;
        // One after the other without an answer doesn't put off the check.
        if (!std::exchange(waiting, true)) checkIn(2);
        MediaKeyPort::send(name, MediaKeyPort::State, content);
    }
    if (held) return;
    events.report(now);
    played = played || playing;
}

void MediaKeyLink::received(MediaKeyPort::Message message, NSDictionary *content) {
    switch (message) {
    case MediaKeyPort::Hello:
        if (const pid_t running = [content[@"process"] intValue]; running != process) watch(running);
        answered();
        // Player was updated or built again since this helper started. Its end starts the new one.
        if (![content[@"file"] isEqual:file]) MediaKeyPort::send(name, MediaKeyPort::End);
        else if (!answers) {
            answers = true;
            report();
        }
        break;
    case MediaKeyPort::Reported:
        // One for an earlier state says nothing about this one.
        if ([content[@"number"] intValue] == number) waiting = false;
        answered();
        if (waiting || !offered || held) break;
        held = true;
        played = false;
        events.report(nil);
        break;
    case MediaKeyPort::Command:
        events.command(MediaCommand([content[@"action"] intValue]), [content[@"value"] doubleValue]);
        break;
    case MediaKeyPort::End:
    case MediaKeyPort::State:
    case MediaKeyPort::Leaving: break;
    }
}

void MediaKeyLink::connect() {
    port = std::make_unique<MediaKeyPort>([name stringByAppendingString:@".player"],
        ^(MediaKeyPort::Message message, NSDictionary *content) { received(message, content); });
    // Another Player has the helper.
    if (!port->listening()) return;
    timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(timer, ^{ check(); });
    checkIn(2);
    dispatch_resume(timer);
    if (!MediaKeyPort::send(name, MediaKeyPort::Hello, @{@"process": @(getpid())})) start();
}

void MediaKeyLink::disconnect() {
    // The port goes first. A helper that is only starting then finds no Player and ends by itself, and one
    // that has found it already listens.
    port.reset();
    MediaKeyPort::send(name, MediaKeyPort::End);
    if (timer) dispatch_source_cancel(timer);
    timer = nil;
    if (const pid_t last = process) {
        NSString *helper = program;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ end(last, helper); });
    }
    unwatch();
    answers = waiting = false;
    starts = 0;
}

// Tells a helper that hangs from one that has nothing to say. macOS would still give it the keys. A single
// answer can be missing when Player itself was held up, so it takes two.
void MediaKeyLink::check() {
    checkIn(2);
    if (process && ++unanswered > 2) {
        checkIn(60);
        lost();
        end(process, program);
    } else if (waiting) {
        report();
    } else if (!MediaKeyPort::send(name, MediaKeyPort::Hello, @{@"process": @(getpid())}) && !process) {
        start();
    }
}

void MediaKeyLink::checkIn(int seconds) {
    if (!timer) return;
    dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, seconds * NSEC_PER_SEC), DISPATCH_TIME_FOREVER, seconds * NSEC_PER_SEC / 8);
}

// In History, Player can be open for days, and shouldn't wake up often for this.
void MediaKeyLink::answered() {
    unanswered = 0;
    checkIn(open || waiting ? 2 : 60);
}

void MediaKeyLink::lost() {
    if (!answers) return;
    answers = waiting = false;
    report();
}

void MediaKeyLink::start() {
    // One that keeps failing isn't worth another try.
    if (++starts > 3) {
        if (timer) dispatch_source_cancel(timer);
        timer = nil;
        return;
    }
    checkIn(2);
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
    watch(child);
}

void MediaKeyLink::watch(pid_t running) {
    unwatch();
    process = running;
    ended = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, running, DISPATCH_PROC_EXIT, dispatch_get_main_queue());
    dispatch_source_set_event_handler(ended, ^{
        unwatch();
        lost();
        start();
    });
    dispatch_resume(ended);
}

void MediaKeyLink::unwatch() {
    if (ended) dispatch_source_cancel(ended);
    ended = nil;
    process = 0;
    unanswered = 0;
}
