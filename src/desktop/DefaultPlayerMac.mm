#include "DefaultPlayer.h"
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

namespace {
bool opens(UTType *type) {
    NSURL *handler = [NSWorkspace.sharedWorkspace URLForApplicationToOpenContentType:type];
    return [handler.URLByResolvingSymlinksInPath isEqual:NSBundle.mainBundle.bundleURL.URLByResolvingSymlinksInPath];
}

// macOS may ask for consent for each change. Stop on cancellation.
void requestNext(QStringList remaining, DefaultPlayer::Completion done) {
    if (remaining.isEmpty()) return done(true);
    UTType *type = [UTType typeWithIdentifier:remaining.takeFirst().toNSString()];
    if (!type) return done(false);
    [NSWorkspace.sharedWorkspace setDefaultApplicationAtURL:NSBundle.mainBundle.bundleURL
        toOpenContentType:type completionHandler:^(NSError *error) {
            dispatch_async(dispatch_get_main_queue(), ^{
                if (error) done(false);
                else requestNext(remaining, done);
            });
        }];
}
}

DefaultPlayer::System DefaultPlayer::platform(Kind kind) {
    NSBundle *bundle = NSBundle.mainBundle;
    if (![bundle.bundleIdentifier isEqualToString:@"com.406labs.player"]) return {};
    NSString *path = bundle.bundleURL.URLByResolvingSymlinksInPath.path;
    if (![path hasPrefix:@"/Applications/"] &&
        ![path hasPrefix:[NSHomeDirectory() stringByAppendingString:@"/Applications/"]]) return {};
    QStringList types;
    NSArray<NSString *> *extensions = kind == Kind::Audio
        ? @[@"mp3", @"m4a", @"flac", @"ogg", @"wav"]
        : @[@"mp4", @"mkv", @"mov", @"webm", @"avi"];
    for (NSString *ext in extensions) {
        UTType *type = [UTType typeWithFilenameExtension:ext];
        if (!type || type.dynamic) return {};
        types << QString::fromNSString(type.identifier);
    }
    return {kind, types, [](const QString &identifier) -> std::optional<bool> {
        @autoreleasepool {
            UTType *type = [UTType typeWithIdentifier:identifier.toNSString()];
            if (!type) return std::nullopt;
            return opens(type);
        }
    }, requestNext};
}
