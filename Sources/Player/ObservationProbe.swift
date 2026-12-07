import Foundation
import Observation
import PlayerPresentation

/// Reports every change to the values `read` touches, synchronously on the thread that
/// makes it (before the new value is stored), then re-registers on the main run loop.
/// Smoke tests use it where they once subscribed to `@Published` publishers.
final class ObservationProbe {
    private let read: () -> Void
    private let onChange: () -> Void
    private var active = true

    init(_ read: @escaping () -> Void, onChange: @escaping () -> Void) {
        self.read = read; self.onChange = onChange
        arm()
    }

    func cancel() { active = false }

    private func arm() {
        guard active else { return }
        withObservationTracking(read) { [weak self] in
            guard let self, self.active else { return }
            self.onChange()
            RunLoopScheduler.shared.perform { [weak self] in self?.arm() }
        }
    }
}
