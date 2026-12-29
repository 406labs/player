#include "DesktopMedia.h"
#include "macos/MediaKeyLink.h"
#include "macos/RemoteCommands.h"
#include <QWindow>
#import <AppKit/AppKit.h>
#import <IOKit/pwr_mgt/IOPMLib.h>

namespace {
class MacMedia final : public DesktopMediaBackend {
    // Player reports to macOS by itself, or its helper does while the key also continues the last video.
    NowPlaying own;
    MediaKeyLink link;
    NSDictionary *now = nil, *later = nil;
    // Whether the helper is wanted, something plays, and macOS has heard the latter from Player itself.
    bool continues = false, playing = false, played = false;
    IOPMAssertionID assertion = kIOPMNullAssertionID;

    void preventSleep(bool enabled) {
        if (enabled == (assertion != kIOPMNullAssertionID)) return;
        if (enabled) {
            if (IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep,
                    kIOPMAssertionLevelOn, CFSTR("Player video playback"), &assertion) != kIOReturnSuccess) {
                assertion = kIOPMNullAssertionID;
                qWarning("Could not prevent display sleep during playback");
            }
        } else {
            IOPMAssertionRelease(assertion);
            assertion = kIOPMNullAssertionID;
        }
    }

    // macOS gives the keys to the app that says it plays. Once Player has said so itself, the helper can only
    // take them over while something plays. A paused video would lose them.
    void report() {
        const bool helped = continues && link.ready(), hand = helped && (playing || !played);
        if (helped) link.report(hand ? now : nil, later);
        if (hand) {
            own.report(nil);
            played = false;
        } else {
            own.report(now);
            played = played || playing;
        }
    }

    static NSString *helper(NSString *file) {
        return [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:
            [@"Contents/Helpers/PlayerMediaKey.app/Contents/" stringByAppendingString:file]];
    }

public:
    explicit MacMedia(DesktopMedia &controller)
        : own([&](MediaCommand action) { return remoteCommandHandler(controller, action); }),
          link(helper(@"MacOS/PlayerMediaKey"), [NSBundle.mainBundle.bundleIdentifier ?: @"" stringByAppendingString:@".media-key"],
               {[&controller](MediaCommand action, double value) { controller.command(action, value); },
                [this] { report(); },
                [&controller] { controller.continueLast(); }}) {}

    // Since macOS 14, an app in the background can only ask to become active, and macOS may refuse. Its
    // window can still go in front of the others. Opening an app that already runs has the system bring it
    // to the foreground, with the Space its window is in.
    void bringForward(QWindow &window) override {
        DesktopMediaBackend::bringForward(window);
        if (NSApp.active || !window.isVisible()) return;
        [((__bridge NSView *)reinterpret_cast<void *>(window.winId())).window orderFrontRegardless];
        auto options = [NSWorkspaceOpenConfiguration configuration];
        options.addsToRecentItems = NO;
        // Another copy of Player may run from elsewhere.
        options.allowsRunningApplicationSubstitution = NO;
        [NSWorkspace.sharedWorkspace openApplicationAtURL:NSBundle.mainBundle.bundleURL configuration:options
            completionHandler:^(NSRunningApplication *, NSError *error) {
                if (error) qWarning("Could not bring Player to the front: %s", error.localizedDescription.UTF8String);
            }];
    }

    void publish(const DesktopMediaState &s, bool) override {
        preventSleep(s.inhibitSleep());
        playing = s.loaded && !s.paused;
        now = !s.playable() ? nil : @{
            @"title": s.title.toNSString(),
            @"video": @(s.video),
            @"paused": @(s.paused),
            @"duration": @(s.duration),
            @"position": @(s.position),
            @"rate": @(s.rate),
            @"previous": @(s.accepts(MediaCommand::Previous)),
            @"next": @(s.accepts(MediaCommand::Next)),
            @"seek": @(s.accepts(MediaCommand::Seek))
        };
        later = s.lastVideo.isEmpty() ? nil : @{@"title": s.lastVideo.toNSString(), @"video": @YES, @"paused": @YES};
        // Turning the setting off ends the helper, so Player reports by itself first.
        continues = s.continues;
        report();
        link.enable(continues);
    }

    ~MacMedia() override { preventSleep(false); }
};
}

std::unique_ptr<DesktopMediaBackend> DesktopMediaBackend::create(DesktopMedia &controller, QWindow &) {
    return std::make_unique<MacMedia>(controller);
}
