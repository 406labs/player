#include "MediaKeyHolder.h"
#include "MediaKeyLink.h"
#include "SpawnedProcess.h"
#include <QDebug>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <libproc.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <utility>
#import <AppKit/AppKit.h>
#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; dump(); return 1; } } while (false)

// Player and its helper run as processes of their own, like the real ones. This program is both of them, and
// they write down what they would tell macOS instead of telling it. So the test plays nothing, gets no media
// keys, and opens no app.
namespace {
NSString *folder, *name;

NSString *place(NSString *file) { return [folder stringByAppendingPathComponent:file]; }

void note(NSString *file, NSString *text) {
    const int log = open(place(file).fileSystemRepresentation, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    dprintf(log, "%s\n", text.UTF8String);
    close(log);
}

NSArray<NSString *> *lines(NSString *file) {
    NSString *text = [NSString stringWithContentsOfFile:place(file) encoding:NSUTF8StringEncoding error:nil];
    NSMutableArray *result = [[text componentsSeparatedByString:@"\n"] mutableCopy];
    [result removeLastObject];
    return result;
}

// What the helper told macOS, what Player told it by itself, and what else Player did.
NSArray<NSString *> *logs() { return @[@"helper", @"own", @"player"]; }

void dump() {
    for (NSString *file in logs()) {
        NSArray *all = lines(file);
        const NSUInteger skipped = all.count > 20 ? all.count - 20 : 0;
        NSString *recent = [[all subarrayWithRange:NSMakeRange(skipped, all.count - skipped)] componentsJoinedByString:@" / "];
        qCritical().noquote() << file.UTF8String << "log:" << recent.UTF8String;
    }
}

NSString *text(NSDictionary *state) {
    if (!state) return @"nothing";
    return [NSString stringWithFormat:@"%@ %@ %d", state[@"title"], [state[@"paused"] boolValue] ? @"paused" : @"playing", [state[@"position"] intValue]];
}

NSDictionary *video(bool paused, int position = 0, NSString *title = @"Episode") {
    return @{@"title": title, @"video": @YES, @"paused": @(paused), @"duration": @1200., @"position": @(double(position)), @"rate": @1.,
             @"previous": @NO, @"next": @YES, @"seek": @YES};
}

int runHelper(const char *program) {
    note(@"helpers", @(getpid()).stringValue);
    static MediaKeyHolder holder(name, @(program), place(@"Player.app"), {
        [](NSDictionary *state) { note(@"helper", text(state)); },
        [] { note(@"helper", @"opens Player"); },
        [] { note(@"helper", @"ends"); exit(0); },
    });
    // The keys come from the test.
    static MediaKeyPort keys([name stringByAppendingString:@".keys"], ^(MediaKeyPort::Message, NSDictionary *key) {
        holder.key(MediaCommand([key[@"action"] intValue]), [key[@"value"] doubleValue]);
    });
    holder.run();
    return 0;
}

int runPlayer(const char *program, NSString *setting) {
    static MediaKeyLink *link;
    static NSDictionary *now = nil, *later = nil;
    static NSString *told = @"nothing";
    link = new MediaKeyLink(@(program), name, {
        [](MediaCommand action, double value) { note(@"player", [NSString stringWithFormat:@"key %d %.1f", int(action), value]); },
        [] { return now; },
        [] { return later; },
        [](NSDictionary *state) {
            NSString *next = text(state);
            if (![next isEqual:told]) note(@"own", next);
            told = next;
        },
    });
    // The test tells it what to do with the messages that Player would send itself. A state with number 1 is
    // an open file, and one with number 2 is History.
    static MediaKeyPort orders([name stringByAppendingString:@".orders"], ^(MediaKeyPort::Message message, NSDictionary *content) {
        if (message == MediaKeyPort::State) {
            now = content[@"now"];
            later = content[@"later"];
            // Normal playback moves on without anybody hearing of it.
            const int number = [content[@"number"] intValue];
            if (number) link->publish(true, number == 1);
            else note(@"player", @"plays on");
        } else if (message == MediaKeyPort::End) {
            link->publish(false, false);
        } else if (message == MediaKeyPort::Leaving) {
            // Player needs a moment to quit.
            delete link;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{ exit(0); });
        }
    });
    link->publish(![setting isEqual:@"off"], false);
    // The helper is only starting here.
    if ([setting hasPrefix:@"on, off"]) link->publish(false, false);
    if ([setting isEqual:@"on, off, on"]) link->publish(true, false);
    note(@"player", @"started");
    CFRunLoopRun();
    return 0;
}

double uptime() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }
bool until(BOOL (^passed)(), double seconds = 15) {
    for (const double end = uptime() + seconds; uptime() < end;) @autoreleasepool {
        if (passed()) return true;
        if (CFRunLoopRunInMode(kCFRunLoopDefaultMode, .01, false) == kCFRunLoopRunFinished) usleep(10000);
    }
    return false;
}
void pass(double seconds) { until(^BOOL { return NO; }, seconds); }

bool last(NSString *file, NSString *line) { return until(^BOOL { return [lines(file).lastObject isEqual:line]; }); }
bool wrote(NSString *file, NSString *line) { return until(^BOOL { return [lines(file) containsObject:line]; }); }
void forget() { for (NSString *file in logs()) unlink(place(file).fileSystemRepresentation); }
pid_t helper() { return lines(@"helpers").lastObject.intValue; }
bool running(pid_t process) { return kill(process, 0) == 0; }
bool gone(pid_t process) { return until(^BOOL { return !running(process); }); }

NSString *self() { return NSProcessInfo.processInfo.arguments.firstObject; }
pid_t player = 0;
bool launch(NSString *program, NSString *setting = @"on") {
    forget();
    player = SpawnedProcess::start(QString::fromNSString(self()), {"--player", QString::fromNSString(program), QString::fromNSString(setting)}, -1, STDERR_FILENO);
    return wrote(@"player", @"started");
}
void order(MediaKeyPort::Message message, NSDictionary *content = @{}) { MediaKeyPort::send([name stringByAppendingString:@".orders"], message, content); }
// The helper has it, and Player doesn't tell macOS anything by itself any more.
bool playsThroughHelper() {
    order(MediaKeyPort::State, @{@"number": @1, @"now": video(false), @"later": video(true)});
    return last(@"helper", @"Episode playing 0") && until(^BOOL {
        NSString *own = lines(@"own").lastObject;
        return !own || [own isEqual:@"nothing"];
    });
}
bool playsOn(int position) {
    order(MediaKeyPort::State, @{@"number": @0, @"now": video(false, position), @"later": video(true, position)});
    return last(@"player", @"plays on");
}
void press(MediaCommand action = MediaCommand::Toggle, double value = 0) {
    MediaKeyPort::send([name stringByAppendingString:@".keys"], MediaKeyPort::Command, @{@"action": @(int(action)), @"value": @(value)});
}
bool closed() {
    const pid_t process = std::exchange(player, 0);
    return waitpid(process, nullptr, 0) == process;
}
void crashPlayer() {
    kill(player, SIGKILL);
    closed();
}

uint64_t memory(pid_t process) {
    rusage_info_v4 usage{};
    return proc_pid_rusage(process, RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t *>(&usage)) ? 0 : usage.ri_phys_footprint;
}

// Another program with the helper's name, or one that hangs or comes from another version, can say anything.
void sendNonsense(NSString *port) {
    NSMutableDictionary *unnamed = [video(false) mutableCopy], *numbered = [video(false) mutableCopy], *undecided = [video(false) mutableCopy],
        *half = [video(false) mutableCopy], *yes = [video(false) mutableCopy];
    [unnamed removeObjectForKey:@"title"];
    numbered[@"title"] = @5;
    undecided[@"paused"] = @"no";
    half[@"paused"] = @.5;
    yes[@"duration"] = @YES;
    for (id state in @[@"Episode", @[], @{}, unnamed, numbered, undecided, half, yes]) {
        MediaKeyPort::send(port, MediaKeyPort::State, @{@"number": @1, @"now": state});
        MediaKeyPort::send(port, MediaKeyPort::State, @{@"number": @1, @"later": state});
    }
    // A closed Player doesn't play.
    MediaKeyPort::send(port, MediaKeyPort::State, @{@"number": @1, @"later": video(false)});
    MediaKeyPort::send(port, MediaKeyPort::Leaving, @{@"later": video(false)});
    for (id number in @[@"1", @-1, @1.5, @(NAN), @[], @NO, @YES]) {
        MediaKeyPort::send(port, MediaKeyPort::State, @{@"number": number, @"now": video(true)});
        MediaKeyPort::send(port, MediaKeyPort::Reported, @{@"number": number});
        MediaKeyPort::send(port, MediaKeyPort::Hello, @{@"process": number});
        MediaKeyPort::send(port, MediaKeyPort::Command, @{@"action": number, @"value": @0});
    }
    for (id action in @[@6, @8, @9]) MediaKeyPort::send(port, MediaKeyPort::Command, @{@"action": action, @"value": @0});
    for (id value in @[@"1", @(NAN), @(INFINITY)]) MediaKeyPort::send(port, MediaKeyPort::Command, @{@"action": @5, @"value": value});
    MediaKeyPort::send(port, MediaKeyPort::Hello, @{@"process": @(getpid()), @"file": @1});
    for (int message = 0; message < 9; ++message)
        if (message != MediaKeyPort::End && message != MediaKeyPort::Leaving) MediaKeyPort::send(port, MediaKeyPort::Message(message));
}

int test() {
    NSFileManager *files = NSFileManager.defaultManager;
    NSString *program = place(@"program"), *update = place(@"update"), *app = place(@"Player.app");
    CHECK([files createDirectoryAtPath:app withIntermediateDirectories:NO attributes:nil error:nil]);
    CHECK([files copyItemAtPath:self() toPath:program error:nil] && [files copyItemAtPath:self() toPath:update error:nil]);

    // Player ends a process that hangs only if it runs the helper's file. Two missing files aren't the same one.
    CHECK(MediaKeyPort::sameFile(program, program) && !MediaKeyPort::sameFile(program, update));
    CHECK(!MediaKeyPort::sameFile(place(@"missing"), program) && !MediaKeyPort::sameFile(program, place(@"missing")));
    CHECK(!MediaKeyPort::sameFile(place(@"missing"), place(@"missing too")) && !MediaKeyPort::sameFile(place(@"missing"), place(@"missing")));

    // Without a helper in the app, Player tells macOS by itself. With the setting off, none starts.
    CHECK(launch(place(@"missing")));
    order(MediaKeyPort::State, @{@"number": @1, @"now": video(false), @"later": video(true)});
    CHECK(last(@"own", @"Episode playing 0"));
    crashPlayer();
    CHECK(launch(program, @"off"));
    pass(.3);
    CHECK(!lines(@"helpers").count);
    crashPlayer();

    // Turned off while the helper starts, the setting leaves none behind. Turned on again, it leaves one.
    CHECK(launch(program, @"on, off"));
    CHECK(until(^BOOL { return lines(@"helpers").count == 1; }) && gone(helper()));
    CHECK(running(player) && !lines(@"helper").count);
    crashPlayer();
    CHECK(launch(program, @"on, off, on") && playsThroughHelper());
    CHECK(until(^BOOL {
        int count = 0;
        for (NSString *process in lines(@"helpers")) count += running(process.intValue);
        return count == 1;
    }));
    order(MediaKeyPort::End);
    CHECK(until(^BOOL {
        for (NSString *process in lines(@"helpers")) if (running(process.intValue)) return NO;
        return YES;
    }));
    CHECK(last(@"own", @"Episode playing 0"));
    crashPlayer();

    // It says what Player says, and passes the keys on.
    CHECK(launch(program) && playsThroughHelper());
    const pid_t original = helper();
    CHECK(getsid(original) == original);
    press(MediaCommand::Seek, 12.5);
    CHECK(last(@"player", @"key 5 12.5"));
    const NSUInteger said = lines(@"helper").count;
    sendNonsense(name);
    press(MediaCommand::Pause);
    CHECK(last(@"player", @"key 1 0.0") && lines(@"helper").count == said);
    // A Hello that doesn't come from a helper doesn't end the one that runs.
    MediaKeyPort::send([name stringByAppendingString:@".player"], MediaKeyPort::Hello, @{@"process": @(getpid())});
    pass(.3);
    CHECK(running(original) && lines(@"helper").count == said);
    order(MediaKeyPort::State, @{@"number": @1, @"later": video(true)});
    CHECK(last(@"helper", @"nothing"));
    CHECK(playsThroughHelper());

    // Only one runs, also when it's started twice.
    const pid_t second = SpawnedProcess::start(QString::fromNSString(program), {"--hold"}, -1, STDERR_FILENO);
    int status = -1;
    CHECK(waitpid(second, &status, 0) == second && WIFEXITED(status) && !WEXITSTATUS(status) && running(original));
    note(@"helpers", @(original).stringValue);

    // Player quits. macOS hears where the video stopped. The key opens Player again, but not before it's gone.
    CHECK(playsOn(300));
    order(MediaKeyPort::Leaving);
    CHECK(last(@"helper", @"Episode paused 300"));
    press();
    pass(.3);
    CHECK(running(player) && last(@"helper", @"Episode paused 300"));
    CHECK(last(@"helper", @"opens Player") && running(original));
    CHECK(closed());

    // That was for one launch. Player finds the same helper, which doesn't open it again.
    CHECK(launch(program) && playsThroughHelper() && helper() == original);
    order(MediaKeyPort::Leaving);
    CHECK(last(@"helper", @"Episode paused 0"));
    press(MediaCommand::Pause);
    CHECK(closed());
    pass(.3);
    CHECK(![lines(@"helper") containsObject:@"opens Player"]);

    // While Player is closed, only the keys that play open it.
    CHECK(launch(program) && playsThroughHelper());
    crashPlayer();
    CHECK(last(@"helper", @"Episode paused 0"));
    forget();
    // What Player sent last can still arrive now, and changes nothing.
    MediaKeyPort::send(name, MediaKeyPort::State, @{@"number": @1, @"now": video(false), @"later": video(true)});
    MediaKeyPort::send(name, MediaKeyPort::Leaving, @{@"later": video(true)});
    for (auto action : {MediaCommand::Pause, MediaCommand::Previous, MediaCommand::Next, MediaCommand::Seek}) press(action);
    pass(.3);
    CHECK(!lines(@"helper").count);
    press(MediaCommand::Play);
    CHECK(until(^BOOL { return lines(@"helper").count == 1; }) && last(@"helper", @"opens Player"));
    press();
    CHECK(until(^BOOL { return lines(@"helper").count == 2; }) && last(@"helper", @"opens Player"));

    // The helper crashes. Player tells macOS at once where the video is by now, and starts another helper a
    // few times.
    CHECK(launch(program) && playsThroughHelper() && helper() == original);
    pid_t helped = original;
    for (int i = 0; i < 4; ++i) {
        forget();
        CHECK(playsOn(100 + i));
        NSString *current = [NSString stringWithFormat:@"Episode playing %d", 100 + i];
        kill(helped, SIGKILL);
        CHECK(wrote(@"own", current));
        if (i == 3) break;
        CHECK(last(@"helper", current) && last(@"own", @"nothing") && helper() != helped);
        helped = helper();
    }
    pass(.5);
    CHECK(last(@"own", @"Episode playing 103") && helper() == helped && gone(helped));
    crashPlayer();

    // The helper hangs. Player takes over all the same, and replaces it.
    CHECK(launch(program) && playsThroughHelper());
    helped = helper();
    CHECK(playsOn(40));
    kill(helped, SIGSTOP);
    CHECK(wrote(@"own", @"Episode playing 40") && gone(helped));
    CHECK(last(@"helper", @"Episode playing 40") && last(@"own", @"nothing") && helper() != helped);
    // Turning the setting off ends one that hangs as well.
    helped = helper();
    kill(helped, SIGSTOP);
    order(MediaKeyPort::End);
    CHECK(gone(helped) && last(@"own", @"Episode playing 40"));
    crashPlayer();
    // One that has hung since an earlier Player never says which process it is.
    CHECK(launch(program) && playsThroughHelper());
    helped = helper();
    crashPlayer();
    CHECK(last(@"helper", @"Episode paused 0"));
    kill(helped, SIGSTOP);
    CHECK(launch(program) && gone(helped) && playsThroughHelper() && helper() != helped);
    order(MediaKeyPort::End);
    CHECK(gone(helper()));
    crashPlayer();

    // This program is the helper for once, and doesn't say that it has told macOS.
    {
        NSString *receiver = [name stringByAppendingString:@".player"];
        __block NSDictionary *heard = nil;
        __block bool answers = true, confirms = false;
        __block int asked = 0;
        MediaKeyPort standIn(name, ^(MediaKeyPort::Message message, NSDictionary *content) {
            if (message == MediaKeyPort::State) {
                heard = content;
                if (confirms) MediaKeyPort::send(receiver, MediaKeyPort::Reported, @{@"number": content[@"number"]});
            }
            if (message == MediaKeyPort::Hello) ++asked;
            if (message == MediaKeyPort::Hello && answers)
                MediaKeyPort::send(receiver, MediaKeyPort::Hello, @{@"process": @(getpid()), @"file": MediaKeyPort::fileIdentity(program)});
        });
        CHECK(standIn.listening() && launch(program));
        order(MediaKeyPort::State, @{@"number": @1, @"now": video(false), @"later": video(true)});
        CHECK(until(^BOOL { return heard[@"now"] != nil; }) && last(@"own", @"Episode playing 0"));
        // It gets the state again, in case it was lost.
        const int first = [heard[@"number"] intValue];
        CHECK(until(^BOOL { return [heard[@"number"] intValue] > first; }));
        MediaKeyPort::send(receiver, MediaKeyPort::Reported, @{@"number": @(first)});
        sendNonsense(receiver);
        MediaKeyPort::send(receiver, MediaKeyPort::Command, @{@"action": @2, @"value": @0});
        CHECK(last(@"player", @"key 2 0.0") && lines(@"player").count == 2 && lines(@"own").count == 1);
        confirms = true;
        CHECK(last(@"own", @"nothing"));
        // Player asks often whether it's still there while a file is open, but not in History.
        const int before = asked;
        CHECK(until(^BOOL { return asked > before + 1; }));
        order(MediaKeyPort::State, @{@"number": @2, @"now": video(true), @"later": video(true)});
        CHECK(until(^BOOL { return [heard[@"now"][@"paused"] boolValue]; }));
        pass(.3);
        const int idle = asked;
        pass(5);
        CHECK(asked == idle);
        order(MediaKeyPort::State, @{@"number": @1, @"now": video(false), @"later": video(true)});
        CHECK(until(^BOOL { return asked > idle + 1; }) && [lines(@"own").lastObject isEqual:@"nothing"]);
        CHECK(playsOn(70));
        answers = confirms = false;
        CHECK(last(@"own", @"Episode playing 70") && running(player));
        crashPlayer();
    }

    // An update puts another helper at the same path, and the new Player replaces the one that runs.
    CHECK(launch(program) && playsThroughHelper());
    const pid_t outdated = helper();
    crashPlayer();
    CHECK(last(@"helper", @"Episode paused 0"));
    CHECK(!rename(update.fileSystemRepresentation, program.fileSystemRepresentation));
    CHECK(launch(program) && gone(outdated) && playsThroughHelper() && helper() != outdated);

    // What it does for a long time doesn't add up in its memory.
    helped = helper();
    NSString *title = [@"" stringByPaddingToLength:1000 withString:@"Episode " startingAtIndex:0];
    const auto repeat = [&](int times) {
        for (int i = 0; i < times; ++i) @autoreleasepool {
            MediaKeyPort::send(name, MediaKeyPort::State, @{@"number": @0, @"now": video(false, i, title), @"later": video(true)});
        }
        return playsThroughHelper();
    };
    CHECK(repeat(200));
    const uint64_t before = memory(helped);
    CHECK(repeat(4000));
    const uint64_t after = memory(helped);
    if (after > before + 3'000'000) qCritical() << "The helper's memory went from" << before << "to" << after;
    CHECK(before && after <= before + 3'000'000);

    // Turning the setting off ends it. After Player quits, nothing is left that a key could reach, and the next
    // Player doesn't start one either.
    const NSUInteger started = lines(@"helpers").count;
    order(MediaKeyPort::End);
    CHECK(gone(helped) && last(@"helper", @"ends") && last(@"own", @"Episode playing 0"));
    order(MediaKeyPort::Leaving);
    CHECK(closed());
    press();
    pass(.5);
    CHECK([lines(@"helper").lastObject isEqual:@"ends"]);
    CHECK(launch(program, @"off"));
    pass(.5);
    CHECK(lines(@"helpers").count == started);
    crashPlayer();
    // That goes for one that was left over as well.
    CHECK(launch(program) && playsThroughHelper());
    crashPlayer();
    CHECK(last(@"helper", @"Episode paused 0"));
    helped = helper();
    CHECK(launch(program, @"off") && gone(helped));
    crashPlayer();

    // Without a video to continue, it ends with Player.
    CHECK(launch(program));
    order(MediaKeyPort::State, @{@"number": @1, @"now": video(false)});
    CHECK(last(@"helper", @"Episode playing 0"));
    helped = helper();
    crashPlayer();
    CHECK(gone(helped));

    // It stays when an update puts another Player in the same place, and ends when Player is removed.
    CHECK(launch(program) && playsThroughHelper());
    helped = helper();
    crashPlayer();
    CHECK(last(@"helper", @"Episode paused 0"));
    CHECK([files moveItemAtPath:app toPath:place(@"Old.app") error:nil]);
    CHECK([files createDirectoryAtPath:app withIntermediateDirectories:NO attributes:nil error:nil]);
    pass(3.5);
    CHECK(running(helped));
    CHECK([files moveItemAtPath:app toPath:place(@"Trash.app") error:nil]);
    CHECK(gone(helped) && last(@"helper", @"ends"));
    return 0;
}

// macOS has to know the app that the helper is in, or Control Center shows a blank icon and a click opens
// nothing. It doesn't look at apps in temporary folders, so this one is next to the test.
int testRegistration(NSString *parent) {
    NSFileManager *files = NSFileManager.defaultManager;
    const auto known = [] { return [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:name].path; };
    CHECK([files createDirectoryAtPath:place(@"Player.app") withIntermediateDirectories:NO attributes:nil error:nil]);
    NSString *before = [parent stringByAppendingPathComponent:@"Before/Helper.app"], *after = [parent stringByAppendingPathComponent:@"After/Helper.app"];
    NSString *program = @"Contents/MacOS/Helper";
    CHECK([files createDirectoryAtPath:[before stringByAppendingPathComponent:@"Contents/MacOS"] withIntermediateDirectories:YES attributes:nil error:nil]);
    CHECK([files copyItemAtPath:self() toPath:[before stringByAppendingPathComponent:program] error:nil]);
    NSDictionary *info = @{@"CFBundleIdentifier": name, @"CFBundleExecutable": @"Helper", @"CFBundlePackageType": @"APPL", @"LSUIElement": @YES};
    CHECK([info writeToURL:[NSURL fileURLWithPath:[before stringByAppendingPathComponent:@"Contents/Info.plist"]] error:nil]);
    CHECK(!known());
    CHECK(launch([before stringByAppendingPathComponent:program]) && playsThroughHelper());
    CHECK([known() isEqual:before]);
    order(MediaKeyPort::End);
    CHECK(gone(helper()));
    crashPlayer();
    // Player was moved.
    CHECK([files createDirectoryAtPath:after.stringByDeletingLastPathComponent withIntermediateDirectories:NO attributes:nil error:nil]);
    CHECK([files moveItemAtPath:before toPath:after error:nil]);
    CHECK(launch([after stringByAppendingPathComponent:program]) && playsThroughHelper());
    CHECK([known() isEqual:after]);
    order(MediaKeyPort::End);
    CHECK(gone(helper()));
    crashPlayer();
    return 0;
}

// Takes the app above off macOS's list again. Deleting it alone would leave it there for a while.
int removeRegistration(NSString *parent) {
    for (NSString *app in @[@"Before/Helper.app", @"After/Helper.app"]) {
        const pid_t tool = SpawnedProcess::start(QStringLiteral("/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister"),
            {"-u", QString::fromNSString([parent stringByAppendingPathComponent:app])}, -1, -1);
        if (tool > 0) waitpid(tool, nullptr, 0);
    }
    [NSFileManager.defaultManager removeItemAtPath:parent error:nil];
    CHECK(![NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:name]);
    return 0;
}
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc > 1) {
            folder = @(getenv("MEDIA_KEY_TEST"));
            name = [@"com.406labs.player.media-key-test." stringByAppendingString:folder.lastPathComponent];
            if (!strcmp(argv[1], "--hold")) return runHelper(argv[0]);
            return runPlayer(argv[2], @(argv[3]));
        }
        folder = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        name = [@"com.406labs.player.media-key-test." stringByAppendingString:folder.lastPathComponent];
        [NSFileManager.defaultManager createDirectoryAtPath:folder withIntermediateDirectories:NO attributes:nil error:nil];
        setenv("MEDIA_KEY_TEST", folder.fileSystemRepresentation, 1);
        NSString *parent = [NSBundle.mainBundle.executablePath.stringByResolvingSymlinksInPath.stringByDeletingLastPathComponent
            stringByAppendingPathComponent:[@"media-key-" stringByAppendingString:folder.lastPathComponent]];
        int result = test();
        if (!result) result = testRegistration(parent);
        // A failed check can leave them running.
        if (result && player > 0) crashPlayer();
        for (NSString *process in lines(@"helpers")) {
            char path[4096] = "";
            if (proc_pidpath(process.intValue, path, sizeof path) > 0 && [@(path) containsString:folder.lastPathComponent]) kill(process.intValue, SIGKILL);
        }
        if (removeRegistration(parent)) result = 1;
        [NSFileManager.defaultManager removeItemAtPath:folder error:nil];
        return result;
    }
}
