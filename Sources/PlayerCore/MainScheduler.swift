import Foundation

/// Runs work on the UI thread of whichever main loop the platform uses.
///
/// Shared code never calls `DispatchQueue.main`, `RunLoop.main` or `Task { @MainActor }`
/// directly: a GLib main loop drains none of them, so that work would never run under GTK.
public protocol MainScheduler: AnyObject {
    /// Runs `work` on the main thread soon, after the current call stack unwinds.
    func perform(_ work: @escaping () -> Void)
    /// Runs `work` once after `delay` seconds unless the token is cancelled first.
    @discardableResult
    func schedule(after delay: TimeInterval, _ work: @escaping () -> Void) -> SchedulerToken
    /// Runs `work` every `interval` seconds until the token is cancelled.
    func repeating(every interval: TimeInterval, tolerance: TimeInterval, _ work: @escaping () -> Void) -> SchedulerToken
}

/// Cancels a scheduled or repeating block. Cancelling twice is harmless.
public final class SchedulerToken {
    private var onCancel: (() -> Void)?
    public init(onCancel: @escaping () -> Void) { self.onCancel = onCancel }
    public var isCancelled: Bool { onCancel == nil }
    public func cancel() {
        let action = onCancel
        onCancel = nil
        action?()
    }
}

/// Delivers only the most recent value once submissions stop for `delay` seconds.
public final class Coalescer<Value> {
    private let scheduler: MainScheduler
    private let delay: TimeInterval
    private let deliver: (Value) -> Void
    private var pending: SchedulerToken?
    private var latest: Value?

    public init(scheduler: MainScheduler, delay: TimeInterval, deliver: @escaping (Value) -> Void) {
        self.scheduler = scheduler; self.delay = delay; self.deliver = deliver
    }

    public func submit(_ value: Value) {
        latest = value
        pending?.cancel()
        pending = scheduler.schedule(after: delay) { [weak self] in
            guard let self, let value = self.latest else { return }
            self.latest = nil
            self.pending = nil
            self.deliver(value)
        }
    }

    public func cancel() {
        pending?.cancel()
        pending = nil
        latest = nil
    }
}
