#include "DesktopMedia.h"
#include "macos/RemoteCommands.h"
#include <vector>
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
