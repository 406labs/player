#include "NowPlaying.h"
#import <MediaPlayer/MediaPlayer.h>

NowPlaying::NowPlaying(const std::function<RemoteCommandHandler(MediaCommand)> &handler) {
    auto center = MPRemoteCommandCenter.sharedCommandCenter;
    auto bind = [&](MPRemoteCommand *command, MediaCommand action) {
        command.enabled = NO;
        const RemoteCommandHandler handle = handler(action);
        id token = [command addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *event) {
            handle(action == MediaCommand::Seek ? ((MPChangePlaybackPositionCommandEvent *)event).positionTime : 0.);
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

NowPlaying::~NowPlaying() {
    report(nil);
    for (auto &target : targets) [target.command removeTarget:target.token];
}

void NowPlaying::report(NSDictionary *state) {
    if (!state && !active) return;
    active = state != nil;
    auto center = MPRemoteCommandCenter.sharedCommandCenter;
    center.playCommand.enabled = center.pauseCommand.enabled = center.togglePlayPauseCommand.enabled = active;
    center.previousTrackCommand.enabled = [state[@"previous"] boolValue];
    center.nextTrackCommand.enabled = [state[@"next"] boolValue];
    center.changePlaybackPositionCommand.enabled = [state[@"seek"] boolValue];
    auto info = MPNowPlayingInfoCenter.defaultCenter;
    if (!active) {
        info.nowPlayingInfo = nil;
        info.playbackState = MPNowPlayingPlaybackStateStopped;
        return;
    }
    const BOOL paused = [state[@"paused"] boolValue];
    info.nowPlayingInfo = @{
        MPMediaItemPropertyTitle: state[@"title"] ?: @"",
        MPMediaItemPropertyPlaybackDuration: state[@"duration"] ?: @0.,
        MPNowPlayingInfoPropertyElapsedPlaybackTime: state[@"position"] ?: @0.,
        MPNowPlayingInfoPropertyPlaybackRate: paused ? @0. : state[@"rate"] ?: @1.,
        MPNowPlayingInfoPropertyDefaultPlaybackRate: @1.,
        MPNowPlayingInfoPropertyMediaType: @([state[@"video"] boolValue] ? MPNowPlayingInfoMediaTypeVideo : MPNowPlayingInfoMediaTypeAudio)
    };
    info.playbackState = paused ? MPNowPlayingPlaybackStatePaused : MPNowPlayingPlaybackStatePlaying;
}
