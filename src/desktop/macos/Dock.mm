#include "Dock.h"
#import <AppKit/AppKit.h>

void hideHeadlessRun(const QList<QByteArray> &arguments) {
    if (!arguments.contains("--headless")) return;
    // The same key in Info.plist would hide every launch. Changing the app's type once it runs
    // is too late, as its icon has already appeared.
    id info = NSBundle.mainBundle.infoDictionary;
    if ([info isKindOfClass:NSMutableDictionary.class]) info[@"LSBackgroundOnly"] = @"1";
}

bool shownInDock() {
    return NSRunningApplication.currentApplication.activationPolicy == NSApplicationActivationPolicyRegular;
}
