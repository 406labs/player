import Foundation
import PlayerCore

/// What Player publishes to the system's media controls and how their commands act,
/// shared by the macOS media keys and the Linux MPRIS service so both answer alike.
package final class NowPlayingSession {
    package enum Command { case play, pause, toggle, previous, next }
    package enum Outcome { case done, nothingLoaded, noAdjacentFile }
    package enum State { case stopped, paused, playing }

    package struct Snapshot: Equatable {
        package var title: String?
        package var duration: Double = 0
        package var position: Double = 0
        package var state = State.stopped
        /// 0–1, the model's volume divided by 100.
        package var volume: Double = 0
        package var hasVideo = false
        package var canPrevious = false
        package var canNext = false
    }

    /// Fires after anything the snapshot publishes changes, other than the clock advancing.
    package let changed = Signal()
    /// Fires when the position jumps, before `changed`.
    package let seeked = Signal()

    private weak var model: PlayerModel?
    private var seekSubscription: SchedulerToken?

    package init(model: PlayerModel) {
        self.model = model
        let scheduler = model.environment.scheduler
        ObservationBridge(scheduler: scheduler).bind({ [weak model] in
            _ = (model?.media, model?.paused, model?.duration, model?.loaded, model?.tracks, model?.folderQueue, model?.volume)
        }) { [weak self] _ in self?.changed.send() }
        // Seeks change the position without a property the bridge watches.
        seekSubscription = model.playbackDiscontinuity.subscribe { [weak self] in
            scheduler.perform { self?.seeked.send(); self?.changed.send() }
        }
    }

    package var snapshot: Snapshot {
        guard let model else { return Snapshot() }
        var snapshot = Snapshot(volume: model.volume / 100)
        guard model.loaded, let media = model.media else { return snapshot }
        snapshot.title = media.deletingPathExtension().lastPathComponent
        snapshot.duration = model.duration
        snapshot.position = model.position
        snapshot.state = model.paused ? .paused : .playing
        snapshot.hasVideo = model.tracks.contains { $0.kind == "video" }
        snapshot.canPrevious = model.adjacentFile(-1) != nil
        snapshot.canNext = model.adjacentFile(1) != nil
        return snapshot
    }

    package func can(_ command: Command) -> Bool {
        guard let model, model.loaded else { return false }
        switch command {
        case .previous: return model.adjacentFile(-1) != nil
        case .next: return model.adjacentFile(1) != nil
        default: return true
        }
    }

    @discardableResult
    package func perform(_ command: Command) -> Outcome {
        guard let model, model.loaded else { return .nothingLoaded }
        switch command {
        case .toggle: model.togglePause()
        case .play: if model.engine.flag("pause") { model.togglePause() }
        case .pause: if !model.engine.flag("pause") { model.togglePause() }
        case .previous, .next:
            let original = model.media
            model.navigateFolder(command == .previous ? -1 : 1)
            return model.media == original ? .noAdjacentFile : .done
        }
        return .done
    }

    package func seek(by offset: Double) {
        guard let model, model.loaded else { return }
        model.skip(offset)
    }

    package func setPosition(_ seconds: Double) {
        guard let model, model.loaded else { return }
        model.seek(seconds)
    }

    /// Sets the model's volume from a 0–1 level.
    package func setVolume(_ level: Double) {
        guard let model, level.isFinite else { return }
        model.volume = max(0, min(1, level)) * 100
    }

    /// Stops announcing and detaches from the model.
    package func stop() {
        seekSubscription?.cancel(); seekSubscription = nil
        model = nil
    }
}
