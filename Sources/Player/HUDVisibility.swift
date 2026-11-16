import SwiftUI

/// One interruptible clock keeps the controls and mpv subtitle clearance in sync.
final class HUDVisibility: ObservableObject {
    static let duration: TimeInterval = 0.2
    @Published private(set) var progress: Double
    @Published private(set) var isVisible: Bool
    var isAnimating: Bool { progress != (isVisible ? 1 : 0) }
    var onChange: ((Double) -> Void)?
    private let now: () -> TimeInterval
    private let reduceMotion: () -> Bool
    private let automatic: Bool
    private var timer: DispatchSourceTimer?
    private var started: TimeInterval = 0
    private var origin: Double = 0

    init(visible: Bool = false, automatic: Bool = true,
         now: @escaping () -> TimeInterval = { ProcessInfo.processInfo.systemUptime },
         reduceMotion: @escaping () -> Bool = { NSWorkspace.shared.accessibilityDisplayShouldReduceMotion }) {
        isVisible = visible; progress = visible ? 1 : 0
        self.automatic = automatic; self.now = now; self.reduceMotion = reduceMotion
    }

    func setVisible(_ visible: Bool, animated: Bool = true) {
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
        guard progress != target, automatic else { return }
        // Deliver frames on the main queue rather than waiting for AppKit to
        // service run-loop timers during window/layout transitions.
        let timer = DispatchSource.makeTimerSource(queue: .main)
        timer.schedule(deadline: .now(), repeating: .nanoseconds(16_666_667), leeway: .milliseconds(1))
        timer.setEventHandler { [weak self] in self?.advance() }
        self.timer = timer
        timer.resume()
    }

    func advance() {
        let elapsed = min(1, max(0, (now() - started) / Self.duration))
        let eased = elapsed * elapsed * (3 - 2 * elapsed)
        let target = isVisible ? 1.0 : 0.0
        progress = elapsed == 1 ? target : origin + (target - origin) * eased
        onChange?(progress)
        if elapsed == 1 { timer?.cancel(); timer = nil }
    }

    deinit { timer?.cancel() }
}

struct HUDPresentation<Content: View>: View {
    @ObservedObject var visibility: HUDVisibility
    @ViewBuilder var content: () -> Content

    var body: some View {
        content()
            .opacity(visibility.progress)
            .offset(y: (1 - visibility.progress) * 8)
            .allowsHitTesting(visibility.isVisible)
            .accessibilityHidden(!visibility.isVisible)
    }
}
