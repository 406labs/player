import Combine
import PlayerCore
import PlayerPresentation
import SwiftUI

/// Subscribe only while needed, without changing the content's view identity.
/// Keeping the same subtree preserves native sliders, focus and drag state.
struct PlaybackProgressReader<Content: View>: View {
    let progress: PlaybackProgress
    var enabled = true
    @ViewBuilder var content: () -> Content
    private let observation = StateObject(wrappedValue: PlaybackProgressObservation())

    var body: some View {
        let _ = observation.wrappedValue.connect(to: progress, enabled: enabled)
        content()
    }
}

private final class PlaybackProgressObservation: ObservableObject {
    private weak var source: PlaybackProgress?
    private var subscription: SchedulerToken?

    func connect(to progress: PlaybackProgress, enabled: Bool) {
        guard enabled else {
            subscription?.cancel(); subscription = nil; source = nil
            return
        }
        guard source !== progress || subscription == nil else { return }
        subscription?.cancel()
        source = progress
        subscription = progress.changed.subscribe { [weak self] in self?.objectWillChange.send() }
    }

    deinit { subscription?.cancel() }
}
