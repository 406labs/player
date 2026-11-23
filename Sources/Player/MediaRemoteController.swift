import AppKit
import Combine
import MediaPlayer

/// Advertises the active file to macOS so the media key reaches Player even
/// when another window has focus. Hidden tests never claim system playback.
final class MediaRemoteController {
    enum Action { case play, pause, toggle, previous, next }

    private weak var model: PlayerModel?
    private let publishesToSystem: Bool
    private var subscription: AnyCancellable?
    private var seekSubscription: AnyCancellable?
    private(set) var refreshCount = 0
    private var targets: [(MPRemoteCommand, Any, Action)] = []
    private(set) var info: [String: Any]?
    private(set) var state: MPNowPlayingPlaybackState = .stopped

    init(model: PlayerModel, publishesToSystem: Bool = true) {
        self.model = model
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
        subscription = Publishers.CombineLatest3(model.$media, model.$paused, model.$duration)
            .combineLatest(model.$loaded, model.$tracks, model.$folderQueue)
            .receive(on: DispatchQueue.main)
            .sink { [weak self] _ in self?.refresh() }
        seekSubscription = model.playbackDiscontinuity.receive(on: DispatchQueue.main)
            .sink { [weak self] in self?.refresh() }
        refresh()
    }

    @discardableResult
    func handle(_ action: Action) -> MPRemoteCommandHandlerStatus {
        guard let model, model.loaded else { return .noActionableNowPlayingItem }
        switch action {
        case .toggle: model.togglePause()
        case .play: if model.engine.flag("pause") { model.togglePause() }
        case .pause: if !model.engine.flag("pause") { model.togglePause() }
        case .previous, .next:
            let original = model.media
            model.navigateFolder(action == .previous ? -1 : 1)
            refresh()
            return model.media == original ? .noSuchContent : .success
        }
        refresh()
        return .success
    }

    private func refresh() {
        refreshCount += 1
        let available = model?.loaded == true && model?.media != nil
        if available, let model, let media = model.media {
            state = model.paused ? .paused : .playing
            info = [MPMediaItemPropertyTitle: media.deletingPathExtension().lastPathComponent,
                    MPMediaItemPropertyPlaybackDuration: model.duration,
                    MPNowPlayingInfoPropertyElapsedPlaybackTime: model.position,
                    MPNowPlayingInfoPropertyPlaybackRate: model.paused ? 0.0 : 1.0,
                    MPNowPlayingInfoPropertyDefaultPlaybackRate: 1.0,
                    MPNowPlayingInfoPropertyMediaType: model.tracks.contains(where: { $0.kind == "video" })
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

    func canHandle(_ action: Action) -> Bool {
        guard let model, model.loaded else { return false }
        switch action {
        case .previous: return model.folderQueue?.adjacent(-1) != nil
        case .next: return model.folderQueue?.adjacent(1) != nil
        default: return true
        }
    }

    func stop() {
        subscription?.cancel()
        subscription = nil
        seekSubscription?.cancel(); seekSubscription = nil
        model = nil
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
