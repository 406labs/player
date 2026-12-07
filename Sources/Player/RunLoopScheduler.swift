import Foundation
import PlayerCore
import PlayerEngine
import PlayerPresentation

/// The macOS main scheduler. Work runs in the common modes plus `.modalPanel`,
/// so playback events keep draining while a slider tracks or a panel is open.
final class RunLoopScheduler: MainScheduler {
    static let shared = RunLoopScheduler()

    func perform(_ work: @escaping () -> Void) {
        RunLoop.main.perform(inModes: [.common, .modalPanel], block: work)
        // Scheduling a block alone does not wake a sleeping run loop. At EOF
        // there is no playback timer to deliver it on our behalf.
        CFRunLoopWakeUp(CFRunLoopGetMain())
    }

    @discardableResult
    func schedule(after delay: TimeInterval, _ work: @escaping () -> Void) -> SchedulerToken {
        let timer = Timer(timeInterval: delay, repeats: false) { _ in work() }
        RunLoop.main.add(timer, forMode: .common)
        return SchedulerToken { timer.invalidate() }
    }

    func repeating(every interval: TimeInterval, tolerance: TimeInterval, _ work: @escaping () -> Void) -> SchedulerToken {
        let timer = Timer(timeInterval: interval, repeats: true) { _ in work() }
        timer.tolerance = tolerance
        RunLoop.main.add(timer, forMode: .common)
        return SchedulerToken { timer.invalidate() }
    }
}

extension MPVEngine {
    convenience init() throws { try self.init(scheduler: RunLoopScheduler.shared) }
}
