#include "MediaKeyPort.h"
#include "../MediaCommand.h"
#include <cfloat>
#include <climits>
#include <sys/stat.h>

// Foundation has a class for both, so false would also be the number 0.
static bool flag(id value) {
    return value && CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID();
}
// Both also turn down infinity and NaN.
static bool number(id value, double least = -DBL_MAX, double most = DBL_MAX) {
    return [value isKindOfClass:NSNumber.class] && !flag(value) && [value doubleValue] >= least && [value doubleValue] <= most;
}
static bool whole(id value, int least, int most) {
    return number(value, least, most) && [value doubleValue] == [value intValue];
}

// A NowPlaying state, or none.
static bool state(id value) {
    if (!value) return true;
    if (![value isKindOfClass:NSDictionary.class] || ![value[@"title"] isKindOfClass:NSString.class]) return false;
    for (NSString *name in @[@"video", @"paused", @"previous", @"next", @"seek"])
        if (!flag(value[name])) return false;
    for (NSString *amount in @[@"duration", @"position", @"rate"])
        if (!number(value[amount])) return false;
    return true;
}

// What the key continues, or nothing. A closed Player doesn't play.
static bool later(id value) {
    return state(value) && (!value || ([value[@"video"] boolValue] && [value[@"paused"] boolValue]));
}

static bool valid(SInt32 message, id content) {
    if (![content isKindOfClass:NSDictionary.class]) return false;
    switch (message) {
    case MediaKeyPort::Hello:
        return whole(content[@"process"], 2, INT_MAX) && (!content[@"file"] || [content[@"file"] isKindOfClass:NSString.class]);
    case MediaKeyPort::End: return true;
    case MediaKeyPort::State:
        return whole(content[@"process"], 2, INT_MAX) && whole(content[@"number"], 0, INT_MAX) && state(content[@"now"]) && later(content[@"later"]);
    case MediaKeyPort::Leaving: return later(content[@"later"]);
    // Those that NowPlaying takes from macOS, which are the first ones.
    case MediaKeyPort::Command: return whole(content[@"action"], int(MediaCommand::Play), int(MediaCommand::Seek)) && number(content[@"value"]);
    case MediaKeyPort::Reported: return whole(content[@"number"], 0, INT_MAX);
    }
    return false;
}

static CFDataRef received(CFMessagePortRef, SInt32 message, CFDataRef data, void *info) {
    id content = data ? [NSPropertyListSerialization propertyListWithData:(__bridge NSData *)data options:0 format:nil error:nil] : nil;
    if (valid(message, content)) ((__bridge MediaKeyPort::Handler)info)(MediaKeyPort::Message(message), content);
    return nullptr;
}

MediaKeyPort::MediaKeyPort(NSString *name, Handler handler) {
    // The port keeps the copy as well, but only from the next call on.
    const auto kept = CFBridgingRetain([handler copy]);
    CFMessagePortContext context{0, const_cast<void *>(kept), CFRetain, CFRelease, nullptr};
    port = CFMessagePortCreateLocal(nullptr, (__bridge CFStringRef)name, received, &context, nullptr);
    CFRelease(kept);
    if (!port) return;
    auto source = CFMessagePortCreateRunLoopSource(nullptr, port, 0);
    CFRunLoopAddSource(CFRunLoopGetMain(), source, kCFRunLoopCommonModes);
    CFRelease(source);
}

MediaKeyPort::~MediaKeyPort() {
    if (!port) return;
    CFMessagePortInvalidate(port);
    CFRelease(port);
}

bool MediaKeyPort::send(NSString *name, Message message, NSDictionary *content) {
    auto remote = CFMessagePortCreateRemote(nullptr, (__bridge CFStringRef)name);
    // When another process has taken over the name since the last message, the first try can still fail.
    if (!remote) remote = CFMessagePortCreateRemote(nullptr, (__bridge CFStringRef)name);
    if (!remote) return false;
    NSData *data = [NSPropertyListSerialization dataWithPropertyList:content format:NSPropertyListBinaryFormat_v1_0 options:0 error:nil];
    const auto result = CFMessagePortSendRequest(remote, message, (__bridge CFDataRef)data, .05, 0, nullptr, nullptr);
    CFRelease(remote);
    return result == kCFMessagePortSuccess;
}

NSString *MediaKeyPort::fileIdentity(NSString *path) {
    struct stat file;
    if (stat(path.fileSystemRepresentation, &file)) return @"";
    return [NSString stringWithFormat:@"%d.%llu.%ld.%ld", file.st_dev, file.st_ino, file.st_mtimespec.tv_sec, file.st_mtimespec.tv_nsec];
}

bool MediaKeyPort::sameFile(NSString *path, NSString *other) {
    NSString *identity = fileIdentity(path);
    return identity.length && [identity isEqual:fileIdentity(other)];
}
