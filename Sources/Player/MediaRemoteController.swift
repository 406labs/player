import AppKit
import MediaPlayer
import PlayerCore
import PlayerPresentation

/// Advertises the active file to macOS so the media key reaches Player even
/// when another window has focus. Hidden tests never claim system playback.
final class MediaRemoteController {
    typealias Action = NowPlayingSession.Command

    private let session: NowPlayingSession
    private let publishesToSystem: Bool
    private var changeSubscription: SchedulerToken?
    private(set) var refreshCount = 0
    private var targets: [(MPRemoteCommand, Any, Action)] = []
    private(set) var info: [String: Any]?
    private(set) var state: MPNowPlayingPlaybackState = .stopped

    init(model: PlayerModel, publishesToSystem: Bool = true) {
        session = NowPlayingSession(model: model)
        self.publishesToSystem = publishesToSystem
        if publishesToSystem {
            let center = MPRemoteCommandCenter.shared()
            for (command, action) in [(center.playCommand, Action.play),
                                      (center.pauseCommand, .pause),
                                      (center.togglePlayPauseCommand, .toggle),
                                      (center.previousTrackCommand, .previous),
                                      (center.nextTrackCommand, .next)] {
                let target = command.addTarget { [weak self] _ in
                    // Remote commands may arrive off the main thread; all model
                    // and libmpv state changes belong on the main thread.
                    if Thread.isMainThread { return self?.handle(action) ?? .commandFailed }
                    return DispatchQueue.main.sync { self?.handle(action) ?? .commandFailed }
                }
                targets.append((command, target, action))
            }
        }
        changeSubscription = session.changed.subscribe { [weak self] in self?.refresh() }
        refresh()
    }

    @discardableResult
    func handle(_ action: Action) -> MPRemoteCommandHandlerStatus {
        let outcome = session.perform(action)
        if outcome != .nothingLoaded { refresh() }
        switch outcome {
        case .done: return .success
        case .nothingLoaded: return .noActionableNowPlayingItem
        case .noAdjacentFile: return .noSuchContent
        }
    }

    private func refresh() {
        refreshCount += 1
        let snapshot = session.snapshot
        if snapshot.state != .stopped, let title = snapshot.title {
            let playing = snapshot.state == .playing
            state = playing ? .playing : .paused
            info = [MPMediaItemPropertyTitle: title,
                    MPMediaItemPropertyPlaybackDuration: snapshot.duration,
                    MPNowPlayingInfoPropertyElapsedPlaybackTime: snapshot.position,
                    MPNowPlayingInfoPropertyPlaybackRate: playing ? 1.0 : 0.0,
                    MPNowPlayingInfoPropertyDefaultPlaybackRate: 1.0,
                    MPNowPlayingInfoPropertyMediaType: snapshot.hasVideo
                        ? MPNowPlayingInfoMediaType.video.rawValue : MPNowPlayingInfoMediaType.audio.rawValue]
        } else {
            info = nil
            state = .stopped
        }
        guard publishesToSystem else { return }
        for (command, _, action) in targets { command.isEnabled = canHandle(action) }
        MPNowPlayingInfoCenter.default().nowPlayingInfo = info
        // On macOS, publishing metadata alone does not claim media-key routing.
        MPNowPlayingInfoCenter.default().playbackState = state
    }

    func canHandle(_ action: Action) -> Bool { session.can(action) }

    func stop() {
        session.stop()
        info = nil
        state = .stopped
        guard publishesToSystem else { return }
        for (command, target, _) in targets {
            command.removeTarget(target)
            command.isEnabled = false
        }
        targets.removeAll()
        MPNowPlayingInfoCenter.default().nowPlayingInfo = nil
        MPNowPlayingInfoCenter.default().playbackState = .stopped
    }
}
