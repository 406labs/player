#include "DesktopMedia.h"
#include "macos/RemoteCommands.h"
#include <algorithm>
#include <unistd.h>
#include <vector>
#import <AppKit/AppKit.h>
#import <CoreAudio/CoreAudio.h>
#import <Foundation/Foundation.h>
#import <IOKit/pwr_mgt/IOPMLib.h>
#import <MediaPlayer/MediaPlayer.h>

namespace {
constexpr AudioObjectPropertyAddress audioProperty(AudioObjectPropertySelector selector) {
    return {selector, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
}

template <class Value>
bool readAudio(AudioObjectID object, AudioObjectPropertySelector selector, Value &value) {
    const auto address = audioProperty(selector);
    UInt32 size = sizeof value;
    return AudioObjectGetPropertyData(object, &address, 0, nullptr, &size, &value) == noErr;
}

// Whether another app plays sound now, or may be.
bool othersPlaying() {
    const auto address = audioProperty(kAudioHardwarePropertyProcessObjectList);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, nullptr, &size) != noErr) return true;
    std::vector<AudioObjectID> apps(size / sizeof(AudioObjectID));
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &size, apps.data()) != noErr) return true;
    apps.resize(size / sizeof(AudioObjectID));
    return std::any_of(apps.cbegin(), apps.cend(), [](AudioObjectID app) {
        pid_t pid = 0;
        UInt32 playing = 0;
        return readAudio(app, kAudioProcessPropertyPID, pid) && pid != getpid()
            && readAudio(app, kAudioProcessPropertyIsRunningOutput, playing) && playing;
    });
}

class MacMedia final : public DesktopMediaBackend {
    struct Target { MPRemoteCommand *command; id token; };
    std::vector<Target> targets;
    IOPMAssertionID assertion = kIOPMNullAssertionID;
    bool active = false, resumable = false;
    id activation = nil;

    // macOS sends the Play/Pause key to the app that played last, so a paused one has to play for a
    // moment to get it. Player does that only in front, and never takes the key from an app that is heard.
    void askForKey() {
        if (!resumable || !NSApp.active || othersPlaying()) return;
        auto info = MPNowPlayingInfoCenter.defaultCenter;
        info.playbackState = MPNowPlayingPlaybackStatePlaying;
        info.playbackState = MPNowPlayingPlaybackStatePaused;
    }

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
        activation = [NSNotificationCenter.defaultCenter addObserverForName:NSApplicationDidBecomeActiveNotification
            object:nil queue:nil usingBlock:^(NSNotification *) { askForKey(); }];
    }

    void publish(const DesktopMediaState &s, bool) override {
        preventSleep(s.inhibitSleep());
        if (!s.playable() && !active) return;
        active = s.playable();
        const bool asking = s.resumable && !resumable;
        resumable = s.resumable;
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
        if (asking) askForKey();
    }

    ~MacMedia() override {
        [NSNotificationCenter.defaultCenter removeObserver:activation];
        publish({}, false);
        for (auto &target : targets) [target.command removeTarget:target.token];
    }
};
}

std::unique_ptr<DesktopMediaBackend> DesktopMediaBackend::create(DesktopMedia &controller, QWindow &) {
    return std::make_unique<MacMedia>(controller);
}
