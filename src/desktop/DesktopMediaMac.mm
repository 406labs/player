#include "DesktopMedia.h"
#include "macos/RemoteCommands.h"
#include <QWindow>
#include <vector>
#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import <IOKit/pwr_mgt/IOPMLib.h>
#import <MediaPlayer/MediaPlayer.h>

namespace {
class MacMedia final : public DesktopMediaBackend {
    struct Target { MPRemoteCommand *command; id token; };
    std::vector<Target> targets;
    IOPMAssertionID assertion = kIOPMNullAssertionID;
    bool active = false;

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

public:
    explicit MacMedia(DesktopMedia &controller) {
        auto center = MPRemoteCommandCenter.sharedCommandCenter;
        auto bind = [&](MPRemoteCommand *command, MediaCommand action) {
            command.enabled = NO;
            const RemoteCommandHandler handler = remoteCommandHandler(controller, action);
            id token = [command addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *event) {
                handler(action == MediaCommand::Seek
                    ? ((MPChangePlaybackPositionCommandEvent *)event).positionTime : 0.);
                return MPRemoteCommandHandlerStatusSuccess;
            }];
            targets.push_back({command, token});
        };
        bind(center.playCommand, MediaCommand::Play);
        bind(center.pauseCommand, MediaCommand::Pause);
        bind(center.togglePlayPauseCommand, MediaCommand::Toggle);
        bind(center.previousTrackCommand, MediaCommand::Previous);
        bind(center.nextTrackCommand, MediaCommand::Next);
        bind(center.changePlaybackPositionCommand, MediaCommand::Seek);
    }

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
        if (!s.playable() && !active) return;
        active = s.playable();
        auto center = MPRemoteCommandCenter.sharedCommandCenter;
        center.playCommand.enabled = center.pauseCommand.enabled = center.togglePlayPauseCommand.enabled = active;
        center.previousTrackCommand.enabled = s.accepts(MediaCommand::Previous);
        center.nextTrackCommand.enabled = s.accepts(MediaCommand::Next);
        center.changePlaybackPositionCommand.enabled = s.accepts(MediaCommand::Seek);
        auto info = MPNowPlayingInfoCenter.defaultCenter;
        if (!active) {
            info.nowPlayingInfo = nil;
            info.playbackState = MPNowPlayingPlaybackStateStopped;
            return;
        }
        info.nowPlayingInfo = @{
            MPMediaItemPropertyTitle: s.title.toNSString(),
            MPMediaItemPropertyPlaybackDuration: @(s.duration),
            MPNowPlayingInfoPropertyElapsedPlaybackTime: @(s.position),
            MPNowPlayingInfoPropertyPlaybackRate: @(s.paused ? 0. : s.rate),
            MPNowPlayingInfoPropertyDefaultPlaybackRate: @1.,
            MPNowPlayingInfoPropertyMediaType: @(s.video ? MPNowPlayingInfoMediaTypeVideo : MPNowPlayingInfoMediaTypeAudio)
        };
        info.playbackState = s.paused ? MPNowPlayingPlaybackStatePaused : MPNowPlayingPlaybackStatePlaying;
    }

    ~MacMedia() override {
        publish({}, false);
        for (auto &target : targets) [target.command removeTarget:target.token];
    }
};
}

std::unique_ptr<DesktopMediaBackend> DesktopMediaBackend::create(DesktopMedia &controller, QWindow &) {
    return std::make_unique<MacMedia>(controller);
}
