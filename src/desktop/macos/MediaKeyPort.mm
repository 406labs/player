#include "MediaKeyPort.h"
#include <sys/stat.h>

static CFDataRef received(CFMessagePortRef, SInt32 message, CFDataRef data, void *info) {
    id content = data ? [NSPropertyListSerialization propertyListWithData:(__bridge NSData *)data options:0 format:nil error:nil] : nil;
    if ([content isKindOfClass:NSDictionary.class])
        ((__bridge MediaKeyPort::Handler)info)(MediaKeyPort::Message(message), content);
    return nullptr;
}

MediaKeyPort::MediaKeyPort(NSString *name, Handler handler) {
    CFMessagePortContext context{0, (__bridge void *)[handler copy], CFRetain, CFRelease, nullptr};
    port = CFMessagePortCreateLocal(nullptr, (__bridge CFStringRef)name, received, &context, nullptr);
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
