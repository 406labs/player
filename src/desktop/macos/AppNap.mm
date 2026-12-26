#include "AppNap.h"
#import <Foundation/Foundation.h>

void preventAppNap() {
    static id<NSObject> activity;
    if (activity) return;
    // Without the second option macOS still groups short timers together.
    activity = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical
                                                            reason:@"Headless playback checks"];
}
