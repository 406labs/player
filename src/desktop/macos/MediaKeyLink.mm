#include "MediaKeyLink.h"
#include <QDebug>
#import <Foundation/Foundation.h>
#include <csignal>
#include <libproc.h>
#include <vector>
#include <unistd.h>
#include <utility>

static bool runs(pid_t process, NSString *program) {
    char path[PROC_PIDPATHINFO_MAXSIZE];
    return process > 0 && proc_pidpath(process, path, sizeof path) > 0 && MediaKeyPort::sameFile(@(path), program);
}

// The process that runs a program, or 0.
static pid_t find(NSString *program) {
    std::vector<pid_t> all(4096);
    const int bytes = proc_listpids(PROC_UID_ONLY, getuid(), all.data(), int(all.size() * sizeof(pid_t)));
    all.resize(bytes > 0 ? bytes / sizeof(pid_t) : 0);
    for (const pid_t process : all) @autoreleasepool {
        if (runs(process, program)) return process;
    }
    return 0;
}

// Ends a helper that hangs. Its number can belong to another program by now.
static void end(pid_t process, NSString *program) {
    if (runs(process, program)) kill(process, SIGKILL);
}

MediaKeyLink::MediaKeyLink(NSString *program, NSString *name, Events events)
    : name(name), program(program), file(MediaKeyPort::fileIdentity(program)), events(std::move(events)) {}

MediaKeyLink::~MediaKeyLink() {
    if (answers) {
        NSMutableDictionary *content = [NSMutableDictionary dictionary];
        content[@"later"] = events.later();
        MediaKeyPort::send(name, MediaKeyPort::Leaving, content);
    }
    unwatch();
    if (!timer) return;
    dispatch_source_cancel(timer);
    // The setting is off, and that hasn't been checked yet.
    if (!port) endLeft();
}

void MediaKeyLink::publish(bool on, bool isOpen) {
    const bool changed = enabled != on;
    enabled = on;
    open = isOpen;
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
        NSMutableDictionary *content = [@{@"process": @(getpid()), @"number": @(++number)} mutableCopy];
        if (offered) content[@"now"] = now;
        content[@"later"] = events.later();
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
        // A helper always says which file it is.
        if (![content[@"file"] length]) break;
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
    // The setting can be on again before disconnect() has looked for a helper that hangs. look() finds that one too.
    if (timer) dispatch_source_cancel(timer);
    timer = nil;
    port = std::make_unique<MediaKeyPort>([name stringByAppendingString:@".player"],
        ^(MediaKeyPort::Message message, NSDictionary *content) { received(message, content); });
    // Another Player has the helper.
    if (!port->listening()) return;
    look();
}

// Finds the helper, or opens it. If it doesn't come then, macOS may not allow it, and another try could bring up
// the same message again. Player carries on without it.
void MediaKeyLink::look() {
    // One that hangs since an earlier Player never answers, so its process has to be known without that.
    if (const pid_t running = process ? process : find(program); running != process) watch(running);
    if (MediaKeyPort::send(name, MediaKeyPort::Hello, @{@"process": @(getpid())}) || process) checkIn(2);
    else if (!starts) start();
}

void MediaKeyLink::disconnect() {
    // The port goes first. A helper that is only starting then finds no Player and ends by itself, and one
    // that has found it already listens.
    port.reset();
    MediaKeyPort::send(name, MediaKeyPort::End);
    unwatch();
    answers = waiting = false;
    starts = 0;
    // One that hangs does neither, and may not even have said yet which process it is.
    checkIn(2);
}

// Ends a helper that still runs with the setting off. Another Player that listens has the setting on, and it's
// that one's helper by now.
void MediaKeyLink::endLeft() {
    if (MediaKeyPort::send([name stringByAppendingString:@".player"], MediaKeyPort::Hello, @{@"process": @(getpid())})) return;
    if (const pid_t left = find(program)) end(left, program);
}

// Tells a helper that hangs from one that has nothing to say. macOS would still give it the keys. A single
// answer can be missing when Player itself was held up, so it takes two.
void MediaKeyLink::check() {
    if (!port) {
        dispatch_source_cancel(timer);
        timer = nil;
        endLeft();
    } else if (process && ++unanswered > 2) {
        checkIn(60);
        lost();
        end(process, program);
    } else if (waiting) {
        checkIn(2);
        report();
    } else {
        look();
    }
}

void MediaKeyLink::checkIn(int seconds) {
    if (!timer) {
        timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
        dispatch_source_set_event_handler(timer, ^{ check(); });
        dispatch_resume(timer);
    }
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
    // One that keeps ending isn't worth another try.
    if (++starts > 3) return;
    // It says Hello once it runs. Right after an update, macOS can check it for a while before that.
    checkIn(10);
    // It has to be an app of its own to macOS. Player would otherwise stay in the Dock after quitting, as running in
    // the background, for as long as the helper runs. That goes for a program that Player starts by itself, and
    // also for an app that it opens with NSWorkspace, which counts as Player's child. "open" leaves no such trace.
    // A new one, because one that has just ended can still count as running, and not in front.
    NSString *app = program.stringByDeletingLastPathComponent.stringByDeletingLastPathComponent.stringByDeletingLastPathComponent;
    NSArray *arguments = @[@"-n", @"-g", app, @"--args", @"--hold", @(getpid()).stringValue];
    NSError *error = nil;
    [NSTask launchedTaskWithExecutableURL:[NSURL fileURLWithPath:@"/usr/bin/open"] arguments:arguments error:&error terminationHandler:^(NSTask *task) {
        if (task.terminationStatus) qWarning("Could not open the media key helper: %d", task.terminationStatus);
    }];
    if (error) qWarning("Could not start the media key helper: %s", error.localizedDescription.UTF8String);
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
