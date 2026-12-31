#include "DesktopMedia.h"
#include "macos/MediaKeyLink.h"
#include "macos/RemoteCommands.h"
#include <QWindow>
#import <AppKit/AppKit.h>
#import <IOKit/pwr_mgt/IOPMLib.h>

namespace {
class MacMedia final : public DesktopMediaBackend {
    DesktopMedia &controller;
    DesktopMediaState state;
    // Player reports to macOS by itself, or its helper does while the key also continues the last video.
    NowPlaying own;
    MediaKeyLink link;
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

    static NSDictionary *describe(const DesktopMediaState &s, double position) {
        return @{
            @"title": s.title.toNSString(),
            @"video": @(s.video),
            @"paused": @(s.paused),
            @"duration": @(s.duration),
            @"position": @(position),
            @"rate": @(s.rate),
            @"previous": @(s.accepts(MediaCommand::Previous)),
            @"next": @(s.accepts(MediaCommand::Next)),
            @"seek": @(s.accepts(MediaCommand::Seek))
        };
    }

    // Where the last video stopped is only known once it has been saved, so this asks each time.
    NSDictionary *last() const {
        const auto video = controller.last();
        return video.playable() ? describe(video, video.position) : nil;
    }

    static NSString *helper(NSString *file) {
        return [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:
            [@"Contents/Helpers/PlayerMediaKey.app/Contents/" stringByAppendingString:file]];
    }

public:
    explicit MacMedia(DesktopMedia &controller)
        : controller(controller), own([&](MediaCommand action) { return remoteCommandHandler(controller, action); }),
          link(helper(@"MacOS/PlayerMediaKey"), [NSBundle.mainBundle.bundleIdentifier ?: @"" stringByAppendingString:@".media-key"],
               {[&controller](MediaCommand action, double value) { controller.command(action, value); },
                // The state doesn't follow normal playback, so its position can be from long ago.
                [this] { return state.loaded ? describe(state, this->controller.position()) : state.resumable ? last() : nil; },
                [this] { return state.continues ? last() : nil; },
                [this](NSDictionary *now) { own.report(now); }}) {}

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
        state = s;
        link.publish(s.continues, s.loaded);
    }

    ~MacMedia() override { preventSleep(false); }
};
}

std::unique_ptr<DesktopMediaBackend> DesktopMediaBackend::create(DesktopMedia &controller, QWindow &) {
    return std::make_unique<MacMedia>(controller);
}
