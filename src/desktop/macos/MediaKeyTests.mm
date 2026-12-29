#include "MediaKeyHolder.h"
#include "MediaKeyLink.h"
#include "SpawnedProcess.h"
#include <QDebug>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <libproc.h>
#include <sys/wait.h>
#include <unistd.h>
#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; dump(); return 1; } } while (false)

// Player and its helper run as processes of their own, like the real ones. This program is both of them, and
// the helper writes down what it would tell macOS instead of telling it. So the test plays nothing, gets no
// media keys, and opens no app.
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

void dump() {
    for (NSString *file in @[@"macos", @"player"]) qCritical().noquote() << file.UTF8String << "log:" << [lines(file) componentsJoinedByString:@" / "].UTF8String;
}

NSString *text(NSDictionary *state) {
    return state ? [NSString stringWithFormat:@"%@ %@", state[@"title"], [state[@"paused"] boolValue] ? @"paused" : @"playing"] : @"nothing";
}

int runHelper(const char *program) {
    note(@"helpers", @(getpid()).stringValue);
    static MediaKeyHolder holder(name, @(program), place(@"Player.app"), {
        [](NSDictionary *state) { note(@"macos", text(state)); },
        [] { note(@"macos", @"opens Player"); },
        [] { note(@"macos", @"ends"); exit(0); },
    });
    // The keys come from the test.
    static MediaKeyPort keys([name stringByAppendingString:@".keys"], ^(MediaKeyPort::Message, NSDictionary *key) {
        holder.key(MediaCommand([key[@"action"] intValue]), [key[@"value"] doubleValue]);
    });
    if (!holder.start()) return 0;
    CFRunLoopRun();
    return 0;
}

int runPlayer(const char *program, bool on) {
    static MediaKeyLink *link;
    link = new MediaKeyLink(@(program), name, {
        [](MediaCommand action, double value) { note(@"player", [NSString stringWithFormat:@"key %d %.1f", int(action), value]); },
        [] { note(@"player", link->ready() ? @"helped" : @"alone"); },
        [] { note(@"player", @"continues"); },
    });
    // The test tells it what to do with the messages that Player would send itself.
    static MediaKeyPort orders([name stringByAppendingString:@".orders"], ^(MediaKeyPort::Message message, NSDictionary *content) {
        if (message == MediaKeyPort::State) link->report(content[@"now"], content[@"later"]);
        else if (message == MediaKeyPort::End) link->enable(false);
        else if (message == MediaKeyPort::Leaving) {
            // Player needs a moment to quit.
            delete link;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{ exit(0); });
        }
    });
    link->enable(on);
    note(@"player", @"started");
    CFRunLoopRun();
    return 0;
}

bool until(BOOL (^passed)()) {
    for (int i = 0; i < 1000; ++i) {
        if (passed()) return true;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, .01, false);
    }
    return false;
}

bool last(NSString *file, NSString *line) { return until(^BOOL { return [lines(file).lastObject isEqual:line]; }); }
void pass(double seconds) { CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, false); }
void forget() { for (NSString *file in @[@"macos", @"player"]) unlink(place(file).fileSystemRepresentation); }
pid_t helper() { return lines(@"helpers").lastObject.intValue; }
bool running(pid_t process) { return kill(process, 0) == 0; }
bool gone(pid_t process) { return until(^BOOL { return !running(process); }); }

NSString *self() { return NSProcessInfo.processInfo.arguments.firstObject; }
pid_t startPlayer(NSString *program, bool on = true) {
    return SpawnedProcess::start(QString::fromNSString(self()), {"--player", QString::fromNSString(program), on ? "on" : "off"}, -1, STDERR_FILENO);
}
void order(MediaKeyPort::Message message, NSDictionary *content = @{}) { MediaKeyPort::send([name stringByAppendingString:@".orders"], message, content); }
void press(MediaCommand action = MediaCommand::Toggle, double value = 0) {
    MediaKeyPort::send([name stringByAppendingString:@".keys"], MediaKeyPort::Command, @{@"action": @(int(action)), @"value": @(value)});
}
void crash(pid_t player) {
    kill(player, SIGKILL);
    waitpid(player, nullptr, 0);
}

int test() {
    NSFileManager *files = NSFileManager.defaultManager;
    NSString *program = place(@"helper"), *updated = place(@"updated"), *app = place(@"Player.app");
    CHECK([files createDirectoryAtPath:app withIntermediateDirectories:NO attributes:nil error:nil]);
    CHECK([files copyItemAtPath:self() toPath:program error:nil] && [files copyItemAtPath:self() toPath:updated error:nil]);
    NSDictionary *episode = @{@"title": @"Episode 1", @"paused": @NO}, *paused = @{@"title": @"Episode 1", @"paused": @YES};

    // Without a helper in the app, or with the setting off, there's none.
    pid_t player = startPlayer(place(@"missing"));
    CHECK(last(@"player", @"started"));
    crash(player);
    player = startPlayer(program, false);
    CHECK(until(^BOOL { return lines(@"player").count == 2; }));
    pass(.3);
    CHECK(!lines(@"helpers").count && !lines(@"macos").count);
    crash(player);
    forget();

    // It says what Player says, and passes the keys on.
    player = startPlayer(program);
    CHECK(last(@"player", @"helped"));
    const pid_t original = helper();
    CHECK(getsid(original) == original && !lines(@"macos").count);
    order(MediaKeyPort::State, @{@"now": episode, @"later": paused});
    CHECK(last(@"macos", @"Episode 1 playing"));
    press(MediaCommand::Seek, 12.5);
    CHECK(last(@"player", @"key 5 12.5"));
    order(MediaKeyPort::State, @{@"later": paused});
    CHECK(last(@"macos", @"nothing"));

    // Only one runs, also when it's started twice.
    const pid_t second = SpawnedProcess::start(QString::fromNSString(program), {"--hold"}, -1, STDERR_FILENO);
    int status = -1;
    CHECK(waitpid(second, &status, 0) == second && WIFEXITED(status) && !WEXITSTATUS(status) && running(original));
    note(@"helpers", @(original).stringValue);

    // Player quits. The key opens it again, but not before it's gone.
    forget();
    order(MediaKeyPort::Leaving);
    CHECK(last(@"macos", @"Episode 1 paused"));
    press();
    pass(.3);
    CHECK(running(player) && last(@"macos", @"Episode 1 paused"));
    CHECK(last(@"macos", @"opens Player") && running(original));
    CHECK(waitpid(player, nullptr, 0) == player);
    player = startPlayer(program);
    CHECK(last(@"player", @"continues") && helper() == original);
    order(MediaKeyPort::State, @{@"now": episode, @"later": paused});
    CHECK(last(@"macos", @"Episode 1 playing"));

    // Player crashes. Opened by hand, it doesn't start the video.
    crash(player);
    CHECK(last(@"macos", @"Episode 1 paused"));
    forget();
    player = startPlayer(program);
    CHECK(last(@"player", @"helped"));
    pass(.3);
    CHECK(last(@"player", @"helped") && ![lines(@"macos") containsObject:@"opens Player"]);

    // The helper crashes. Player hears of it at once, and starts another one a few times.
    pid_t helped = original;
    for (int i = 0; i < 4; ++i) {
        forget();
        crash(helped);
        const bool again = i < 3;
        CHECK(until(^BOOL { return [lines(@"player") containsObject:@"alone"]; }));
        if (again) {
            CHECK(last(@"player", @"helped") && helper() != helped);
            helped = helper();
        }
    }
    pass(.3);
    CHECK(last(@"player", @"alone") && !running(helper()));
    crash(player);

    // An update replaces the helper, and the key that opened the new Player still counts.
    forget();
    player = startPlayer(program);
    CHECK(last(@"player", @"helped"));
    order(MediaKeyPort::State, @{@"now": episode, @"later": paused});
    CHECK(last(@"macos", @"Episode 1 playing"));
    const pid_t outdated = helper();
    crash(player);
    CHECK(last(@"macos", @"Episode 1 paused"));
    press();
    CHECK(last(@"macos", @"opens Player"));
    unlink(place(@"player").fileSystemRepresentation);
    player = startPlayer(updated);
    CHECK(last(@"player", @"helped") && [lines(@"player") containsObject:@"continues"]);
    CHECK(gone(outdated) && running(helper()));

    // Turning the setting off ends it, also one that was left over.
    helped = helper();
    order(MediaKeyPort::End);
    CHECK(gone(helped) && last(@"macos", @"ends"));
    crash(player);
    player = startPlayer(program);
    CHECK(until(^BOOL { return helper() != helped; }) && last(@"player", @"helped"));
    order(MediaKeyPort::State, @{@"later": paused});
    CHECK(last(@"macos", @"nothing"));
    crash(player);
    CHECK(last(@"macos", @"Episode 1 paused"));
    helped = helper();
    player = startPlayer(program, false);
    CHECK(gone(helped));
    crash(player);

    // Without a video to continue, it ends with Player.
    player = startPlayer(program);
    CHECK(until(^BOOL { return helper() != helped; }) && last(@"player", @"helped"));
    helped = helper();
    crash(player);
    CHECK(gone(helped));

    // It stays when an update puts another Player in the same place, and ends when Player is removed.
    player = startPlayer(program);
    CHECK(until(^BOOL { return helper() != helped; }) && last(@"player", @"helped"));
    order(MediaKeyPort::State, @{@"later": paused});
    CHECK(last(@"macos", @"nothing"));
    helped = helper();
    crash(player);
    CHECK(last(@"macos", @"Episode 1 paused"));
    CHECK([files moveItemAtPath:app toPath:place(@"Old.app") error:nil]);
    CHECK([files createDirectoryAtPath:app withIntermediateDirectories:NO attributes:nil error:nil]);
    pass(3.5);
    CHECK(running(helped));
    CHECK([files moveItemAtPath:app toPath:place(@"Trash.app") error:nil]);
    CHECK(gone(helped) && last(@"macos", @"ends"));
    return 0;
}
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc > 1) {
            folder = @(getenv("MEDIA_KEY_TEST"));
            name = [@"com.406labs.player.media-key-test." stringByAppendingString:folder.lastPathComponent];
            if (!strcmp(argv[1], "--hold")) return runHelper(argv[0]);
            return runPlayer(argv[2], !strcmp(argv[3], "on"));
        }
        folder = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        name = [@"com.406labs.player.media-key-test." stringByAppendingString:folder.lastPathComponent];
        [NSFileManager.defaultManager createDirectoryAtPath:folder withIntermediateDirectories:NO attributes:nil error:nil];
        setenv("MEDIA_KEY_TEST", folder.fileSystemRepresentation, 1);
        const int result = test();
        // A failed check can leave them running.
        for (NSString *process in lines(@"helpers")) {
            char path[4096] = "";
            if (proc_pidpath(process.intValue, path, sizeof path) > 0 && [@(path) containsString:folder.lastPathComponent]) kill(process.intValue, SIGKILL);
        }
        [NSFileManager.defaultManager removeItemAtPath:folder error:nil];
        return result;
    }
}
