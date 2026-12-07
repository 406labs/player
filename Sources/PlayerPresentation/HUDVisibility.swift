import Foundation
import Observation
#if canImport(PlayerCore)
import PlayerCore
#endif

/// One interruptible clock keeps the controls and mpv subtitle clearance in sync.
@Observable
package final class HUDVisibility {
    package static let duration: TimeInterval = 0.2
    /// The platform's reduce-motion setting; macOS points this at its accessibility preference.
    @ObservationIgnored nonisolated(unsafe) package static var prefersReducedMotion: () -> Bool = { false }
    package private(set) var progress: Double
    package private(set) var isVisible: Bool
    package var isAnimating: Bool { progress != (isVisible ? 1 : 0) }
    @ObservationIgnored package var onChange: ((Double) -> Void)?
    @ObservationIgnored private let now: () -> TimeInterval
    @ObservationIgnored private let reduceMotion: () -> Bool
    @ObservationIgnored private var scheduler: MainScheduler?
    @ObservationIgnored private var timer: SchedulerToken?
    @ObservationIgnored private var started: TimeInterval = 0
    @ObservationIgnored private var origin: Double = 0

    /// Without a scheduler the clock only moves when `advance()` is called, as layout checks do.
    package init(visible: Bool = false, scheduler: MainScheduler?,
                 now: @escaping () -> TimeInterval = { ProcessInfo.processInfo.systemUptime },
                 reduceMotion: @escaping () -> Bool = { HUDVisibility.prefersReducedMotion() }) {
        isVisible = visible; progress = visible ? 1 : 0
        self.scheduler = scheduler; self.now = now; self.reduceMotion = reduceMotion
    }

    /// Lets an owner created before its environment start animating.
    package func attach(scheduler: MainScheduler) { self.scheduler = scheduler }

    package func setVisible(_ visible: Bool, animated: Bool = true) {
        let target = visible ? 1.0 : 0.0
        if !animated || reduceMotion() {
            timer?.cancel(); timer = nil
            isVisible = visible; progress = target; onChange?(progress)
            return
        }
        guard visible != isVisible else { return }
        // Reverse from the current presentation value, never from an endpoint.
        timer?.cancel(); timer = nil
        origin = progress; started = now(); isVisible = visible
        guard progress != target, let scheduler else { return }
        // Roughly one frame per display refresh, delivered on the main loop.
        timer = scheduler.repeating(every: 1.0 / 60, tolerance: 0.001) { [weak self] in self?.advance() }
    }

    package func advance() {
        let elapsed = min(1, max(0, (now() - started) / Self.duration))
        let eased = elapsed * elapsed * (3 - 2 * elapsed)
        let target = isVisible ? 1.0 : 0.0
        progress = elapsed == 1 ? target : origin + (target - origin) * eased
        onChange?(progress)
        if elapsed == 1 { timer?.cancel(); timer = nil }
    }

    deinit { timer?.cancel() }
}
