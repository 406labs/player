import CGtk4
import Foundation
import PlayerCore

/// Runs shared work on the GLib main loop. `g_idle_add` and `g_timeout_add` are
/// thread-safe, so mpv may call `perform` from its own threads.
final class GLibScheduler: MainScheduler {
    static let shared = GLibScheduler()

    /// Owns one scheduled block until GLib destroys its source.
    private final class Source {
        let work: () -> Void
        let repeats: Bool
        var cancelled = false
        init(work: @escaping () -> Void, repeats: Bool) { self.work = work; self.repeats = repeats }
    }

    private static let run: GSourceFunc = { data in
        let source = Unmanaged<Source>.fromOpaque(data!).takeUnretainedValue()
        guard !source.cancelled else { return 0 }
        source.work()
        return source.repeats && !source.cancelled ? 1 : 0
    }

    private static let release: GDestroyNotify = { data in
        Unmanaged<Source>.fromOpaque(data!).release()
    }

    func perform(_ work: @escaping () -> Void) {
        let source = Unmanaged.passRetained(Source(work: work, repeats: false)).toOpaque()
        g_idle_add_full(G_PRIORITY_DEFAULT, Self.run, source, Self.release)
    }

    @discardableResult
    func schedule(after delay: TimeInterval, _ work: @escaping () -> Void) -> SchedulerToken {
        add(interval: delay, repeats: false, work)
    }

    func repeating(every interval: TimeInterval, tolerance: TimeInterval, _ work: @escaping () -> Void) -> SchedulerToken {
        add(interval: interval, repeats: true, work)
    }

    private func add(interval: TimeInterval, repeats: Bool, _ work: @escaping () -> Void) -> SchedulerToken {
        let source = Source(work: work, repeats: repeats)
        let milliseconds = guint(max(0, (interval * 1000).rounded()))
        g_timeout_add_full(G_PRIORITY_DEFAULT, milliseconds, Self.run, Unmanaged.passRetained(source).toOpaque(), Self.release)
        // Marking the source cancelled lets GLib drop it on its next dispatch,
        // which is safe even when the source has already fired and been removed.
        return SchedulerToken { source.cancelled = true }
    }
}
