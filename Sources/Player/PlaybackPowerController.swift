import Combine
import Foundation
import IOKit.pwr_mgt

/// Hold one display-sleep assertion for active video playback, including PiP.
/// Pausing, EOF, unloading a file, and shutdown all release the assertion.
final class PlaybackPowerController {
    private var subscription: AnyCancellable?
    private(set) var assertionID: IOPMAssertionID?

    init(model: PlayerModel) {
        subscription = Publishers.CombineLatest3(model.$loaded, model.$paused, model.$tracks)
            .map { loaded, paused, tracks in loaded && !paused && tracks.contains(where: { $0.kind == "video" }) }
            .removeDuplicates()
            .receive(on: DispatchQueue.main)
            .sink { [weak self] playingVideo in self?.setKeepingDisplayAwake(playingVideo) }
    }

    private func setKeepingDisplayAwake(_ active: Bool) {
        if active {
            guard assertionID == nil else { return }
            var id: IOPMAssertionID = 0
            let result = IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep as CFString,
                IOPMAssertionLevel(kIOPMAssertionLevelOn), "Player video playback" as CFString, &id)
            if result == kIOReturnSuccess { assertionID = id }
            else { NSLog("Could not prevent display sleep during playback: %d", result) }
        } else {
            releaseAssertion()
        }
    }

    private func releaseAssertion() {
        guard let assertionID else { return }
        IOPMAssertionRelease(assertionID)
        self.assertionID = nil
    }

    func stop() {
        subscription?.cancel()
        subscription = nil
        releaseAssertion()
    }

    deinit { releaseAssertion() }
}
