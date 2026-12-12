import Foundation

/// A deterministic scheduler for tests: nothing runs until the test advances its clock.
/// Background work such as intro analysis may hand it blocks from other threads; the
/// blocks still run only on the thread that advances the clock.
public final class ManualScheduler: MainScheduler {
    private struct Entry {
        let id: Int
        var due: TimeInterval
        let interval: TimeInterval?
        let work: () -> Void
    }

    private let lock = NSLock()
    private var clock: TimeInterval = 0
    private var entries: [Entry] = []
    private var nextID = 0

    public var now: TimeInterval { lock.lock(); defer { lock.unlock() }; return clock }

    public init() {}

    public func perform(_ work: @escaping () -> Void) { _ = add(after: 0, interval: nil, work) }

    @discardableResult
    public func schedule(after delay: TimeInterval, _ work: @escaping () -> Void) -> SchedulerToken {
        add(after: delay, interval: nil, work)
    }

    public func repeating(every interval: TimeInterval, tolerance: TimeInterval, _ work: @escaping () -> Void) -> SchedulerToken {
        add(after: interval, interval: interval, work)
    }

    /// Moves the clock forward, running every block that comes due, in deadline order.
    public func advance(by seconds: TimeInterval) {
        let target = now + seconds
        while let work = takeNextDue(before: target) { work() }
        lock.lock(); clock = target; lock.unlock()
    }

    /// Removes or reschedules the next block due by `target` and returns it, to run outside the lock.
    private func takeNextDue(before target: TimeInterval) -> (() -> Void)? {
        lock.lock(); defer { lock.unlock() }
        guard let index = nextDueIndex(before: target) else { return nil }
        var entry = entries[index]
        clock = max(clock, entry.due)
        if let interval = entry.interval {
            entry.due += interval
            entries[index] = entry
        } else {
            entries.remove(at: index)
        }
        return entry.work
    }

    private func nextDueIndex(before target: TimeInterval) -> Int? {
        // A small epsilon absorbs floating-point drift when intervals add up to the target.
        entries.indices.filter { entries[$0].due <= target + 1e-9 }
            .min { (entries[$0].due, entries[$0].id) < (entries[$1].due, entries[$1].id) }
    }

    private func add(after delay: TimeInterval, interval: TimeInterval?, _ work: @escaping () -> Void) -> SchedulerToken {
        lock.lock(); defer { lock.unlock() }
        nextID += 1
        let id = nextID
        entries.append(Entry(id: id, due: clock + max(0, delay), interval: interval, work: work))
        return SchedulerToken { [weak self] in
            guard let self else { return }
            self.lock.lock(); defer { self.lock.unlock() }
            self.entries.removeAll { $0.id == id }
        }
    }
}
