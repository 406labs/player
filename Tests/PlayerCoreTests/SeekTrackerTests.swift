import Testing
@testable import PlayerCore

struct SeekTrackerTests {
    @Test func stalePlaybackSamplesCannotUndoRepeatedBackwardSeeks() {
        var tracker = SeekTracker()
        tracker.request(90, at: 0)
        #expect(tracker.sample(100.2, seeking: false, at: 0.1) == 90)
        tracker.request(80, at: 0.15)
        #expect(tracker.sample(90, seeking: false, at: 0.2) == 80)
        #expect(tracker.sample(80, seeking: true, at: 0.25) == 80)
        #expect(tracker.target == 80)
        #expect(tracker.sample(80.1, seeking: false, at: 0.3) == 80.1)
        #expect(tracker.target == nil)
        #expect(tracker.sample(80.3, seeking: false, at: 0.5) == 80.3)
    }

    @Test func reversingDirectionUsesLatestTarget() {
        var tracker = SeekTracker()
        tracker.request(20, at: 0)
        tracker.request(30, at: 0.1)
        #expect(tracker.sample(20, seeking: false, at: 0.2) == 30)
        #expect(tracker.sample(30, seeking: false, at: 0.3) == 30)
        #expect(tracker.target == nil)
    }

    @Test func failedSeeksEventuallyReturnToActualPlayback() {
        var tracker = SeekTracker()
        tracker.request(0, at: 10)
        #expect(tracker.sample(40, seeking: false, at: 12.9) == 0)
        #expect(tracker.sample(40.1, seeking: false, at: 13) == 40.1)
        #expect(tracker.target == nil)
    }
}
