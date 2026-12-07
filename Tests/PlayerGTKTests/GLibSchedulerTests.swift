import CGtk4
import Foundation
import Observation
import Testing
import PlayerCore
import PlayerPresentation
@testable import PlayerGTK

/// Drains the default GLib main context, as the running app's main loop would.
private func pump(for seconds: TimeInterval = 0) {
    let deadline = Date().addingTimeInterval(seconds)
    repeat {
        while g_main_context_iteration(nil, 0) != 0 {}
        if seconds > 0 { usleep(1_000) }
    } while Date() < deadline
}

@Observable
private final class Counter { var value = 0 }

@Suite(.serialized)
struct GLibSchedulerTests {
    @Test func performRunsOnlyWhenTheLoopIterates() {
        var ran = false
        GLibScheduler.shared.perform { ran = true }
        #expect(!ran)
        pump()
        #expect(ran)
    }

    @Test func performIsSafeFromAnotherThread() {
        var ran = false
        let thread = Thread { GLibScheduler.shared.perform { ran = true } }
        thread.start()
        while !thread.isFinished { usleep(1_000) }
        pump()
        #expect(ran)
    }

    @Test func cancelledTimeoutNeverFires() {
        var fired = false
        let token = GLibScheduler.shared.schedule(after: 0.01) { fired = true }
        token.cancel()
        pump(for: 0.05)
        #expect(!fired)
    }

    @Test func repeatingTimerFiresUntilCancelled() {
        var count = 0
        let token = GLibScheduler.shared.repeating(every: 0.01, tolerance: 0) { count += 1 }
        pump(for: 0.06)
        token.cancel()
        let atCancel = count
        pump(for: 0.04)
        #expect(atCancel >= 2)
        #expect(count == atCancel)
    }

    @Test func observationBridgeAppliesTheLatestValueOncePerBurst() {
        let counter = Counter()
        var applied: [Int] = []
        ObservationBridge(scheduler: GLibScheduler.shared).bind({ counter.value }) { applied.append($0) }
        #expect(applied == [0])
        counter.value = 1
        counter.value = 2
        pump()
        #expect(applied == [0, 2])
        counter.value = 3
        pump()
        #expect(applied == [0, 2, 3])
    }
}
