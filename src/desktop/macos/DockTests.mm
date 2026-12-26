#include "Dock.h"
#import <AppKit/AppKit.h>
#include <QtLogging>

#define CHECK(condition) do { if (!(condition)) { qCritical("Failed at %d: %s", __LINE__, #condition); return 1; } } while (0)

int main() {
    const auto hidden = [] { return [NSBundle.mainBundle.infoDictionary[@"LSBackgroundOnly"] boolValue]; };
    // An ordinary launch keeps its Dock icon. Nothing is launched here, as that would show one.
    CHECK(!hidden());
    hideHeadlessRun({});
    hideHeadlessRun({"Movie.mkv", "--settings", "headless", "--headless-movie.mkv"});
    CHECK(!hidden());
    // A headless run is hidden from the moment macOS knows about it.
    hideHeadlessRun({"--headless", "Movie.mkv"});
    CHECK(hidden());
    [NSApplication sharedApplication];
    CHECK(NSApp.activationPolicy == NSApplicationActivationPolicyProhibited);
    CHECK(!shownInDock());
}
