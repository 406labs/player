#include "../AppIcon.h"
#import <AppKit/AppKit.h>

bool AppIcon::devBuild() {
    // Player.app always runs from its bundle. A program outside one was built from source.
    return ![NSBundle.mainBundle.bundlePath.pathExtension isEqualToString:@"app"]
        || [[NSBundle.mainBundle objectForInfoDictionaryKey:@"PlayerDevBuild"] boolValue];
}

void AppIcon::persist(const QImage &icon) {
    // Once Player exits, the Dock gets its icon from Finder. Keep Contents
    // untouched so the signed executable and its resources stay intact.
    NSURL *bundle = NSBundle.mainBundle.bundleURL;
    NSFileManager *files = NSFileManager.defaultManager;
    if (![bundle.pathExtension isEqualToString:@"app"] || ![files isWritableFileAtPath:bundle.path]) return;

    NSImage *image = nil;
    if (!icon.isNull()) {
        CGImageRef pixels = icon.toCGImage();
        if (!pixels) return;
        image = [[NSImage alloc] initWithCGImage:pixels size:NSZeroSize];
        CGImageRelease(pixels);
    } else if (![files fileExistsAtPath:[bundle.path stringByAppendingPathComponent:@"Icon\r"]]) {
        return;
    }
    if (![NSWorkspace.sharedWorkspace setIcon:image forFile:bundle.path options:0])
        qWarning("Could not update Player's Finder icon");
}
