import Foundation
import IOKit.pwr_mgt
import PlayerPresentation

/// Hold one display-sleep assertion for active video playback, including PiP.
/// The player model decides when video is playing; pausing, EOF, unloading a file,
/// and shutdown all release the assertion.
final class PlaybackPowerController: DisplaySleepInhibitor {
    private(set) var assertionID: IOPMAssertionID?
    private var stopped = false

    func setInhibited(_ active: Bool) {
        guard !stopped else { return }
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
        stopped = true
        releaseAssertion()
    }

    deinit { releaseAssertion() }
}
