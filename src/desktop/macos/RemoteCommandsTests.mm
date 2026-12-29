#include "RemoteCommands.h"
#include <QDebug>
#include <QObject>
#include <cstring>
#include <memory>
#include <vector>
#import <CoreFoundation/CoreFoundation.h>
#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

namespace {
// Stands in for DesktopMedia without a Playback or the system's media keys.
struct Receiver : QObject {
    struct Command { MediaCommand action; double value; bool mainThread; };
    std::vector<Command> received;
    void command(MediaCommand action, double value) { received.push_back({action, value, NSThread.isMainThread}); }
};

const std::vector<MediaCommand> bound = {MediaCommand::Play, MediaCommand::Pause, MediaCommand::Toggle,
    MediaCommand::Previous, MediaCommand::Next, MediaCommand::Seek};
int liveReceivers = 0;

// Registers handlers the way MacMedia does; MediaPlayer keeps them after this frame returns.
__attribute__((noinline)) NSArray<RemoteCommandHandler> *bind(Receiver &receiver) {
    NSMutableArray<RemoteCommandHandler> *handlers = [NSMutableArray array];
    for (auto action : bound) [handlers addObject:remoteCommandHandler(receiver, action)];
    return handlers;
}

// Reuses the stack that held the binding frame, as later work on the main thread would.
__attribute__((noinline)) void clobberStack() {
    volatile unsigned char bytes[16384];
    memset(const_cast<unsigned char *>(bytes), 0xaa, sizeof bytes);
}

// Remote commands arrive on MediaPlayer's own threads.
void deliver(NSArray<RemoteCommandHandler> *handlers, NSUInteger index, size_t times, double value) {
    dispatch_apply(times, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^(size_t) {
        handlers[index](value);
    });
}

// The main queue is FIFO, so everything delivered before this call has run when it returns.
void drainMainQueue() {
    __block bool drained = false;
    dispatch_async(dispatch_get_main_queue(), ^{ drained = true; });
    for (int i = 0; i < 500 && !drained; ++i) CFRunLoopRunInMode(kCFRunLoopDefaultMode, .01, true);
}

struct CountedReceiver : Receiver {
    CountedReceiver() { ++liveReceivers; }
    ~CountedReceiver() override { --liveReceivers; }
};
}

int main() {
    {
        Receiver receiver;
        NSArray<RemoteCommandHandler> *handlers = bind(receiver);
        clobberStack();
        for (NSUInteger i = 0; i < handlers.count; ++i) deliver(handlers, i, 1, 12.5);
        CHECK(receiver.received.empty());
        drainMainQueue();
        CHECK(receiver.received.size() == bound.size());
        for (size_t i = 0; i < bound.size(); ++i) {
            const auto &command = receiver.received[i];
            CHECK(command.action == bound[i] && command.value == 12.5 && command.mainThread);
        }
    }
    {
        Receiver receiver;
        NSArray<RemoteCommandHandler> *handlers = bind(receiver);
        clobberStack();
        const NSUInteger toggle = 2;
        for (int round = 0; round < 20; ++round) {
            deliver(handlers, toggle, 10, 0);
            clobberStack();
            drainMainQueue();
        }
        CHECK(receiver.received.size() == 200);
        for (const auto &command : receiver.received)
            CHECK(command.action == MediaCommand::Toggle && command.mainThread);
    }
    {
        auto receiver = std::make_unique<CountedReceiver>();
        NSArray<RemoteCommandHandler> *handlers = bind(*receiver);
        clobberStack();
        for (NSUInteger i = 0; i < handlers.count; ++i) deliver(handlers, i, 5, 3);
        receiver.reset();
        CHECK(liveReceivers == 0);
        drainMainQueue();
        for (NSUInteger i = 0; i < handlers.count; ++i) deliver(handlers, i, 5, 3);
        drainMainQueue();
    }
}
