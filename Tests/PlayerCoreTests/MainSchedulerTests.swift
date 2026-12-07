import Foundation
import Testing
@testable import PlayerCore

struct MainSchedulerTests {
    @Test func performedBlocksRunOnlyWhenAdvancedAndInOrder() {
        let scheduler = ManualScheduler()
        var log: [Int] = []
        scheduler.perform { log.append(1) }
        scheduler.perform { log.append(2) }
        #expect(log.isEmpty)
        scheduler.advance(by: 0)
        #expect(log == [1, 2])
    }

    @Test func delayedBlocksWaitForTheirDeadline() {
        let scheduler = ManualScheduler()
        var fired = false
        _ = scheduler.schedule(after: 1.5) { fired = true }
        scheduler.advance(by: 1.4)
        #expect(!fired)
        scheduler.advance(by: 0.1)
        #expect(fired)
    }

    @Test func repeatingTimerFiresEachIntervalUntilCancelled() {
        let scheduler = ManualScheduler()
        var count = 0
        let token = scheduler.repeating(every: 0.2, tolerance: 0.02) { count += 1 }
        scheduler.advance(by: 0.6)
        #expect(count == 3)
        token.cancel()
        scheduler.advance(by: 1)
        #expect(count == 3)
    }

    @Test func cancelledDelayedBlockNeverRuns() {
        let scheduler = ManualScheduler()
        var fired = false
        let token = scheduler.schedule(after: 1) { fired = true }
        token.cancel()
        scheduler.advance(by: 2)
        #expect(!fired)
    }

    @Test func coalescerDeliversOnlyTheLastValueAfterTheWindow() {
        let scheduler = ManualScheduler()
        var delivered: [Int] = []
        let coalescer = Coalescer<Int>(scheduler: scheduler, delay: 0.05) { delivered.append($0) }
        coalescer.submit(1); coalescer.submit(2); coalescer.submit(3)
        scheduler.advance(by: 0.04)
        #expect(delivered.isEmpty)
        scheduler.advance(by: 0.01)
        #expect(delivered == [3])
        coalescer.submit(4)
        scheduler.advance(by: 0.05)
        #expect(delivered == [3, 4])
    }
}
