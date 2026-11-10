import Foundation

/// Keep the requested position authoritative until the decoder catches up.
public struct SeekTracker {
    public private(set) var target: Double?
    private var requestedAt: TimeInterval = 0
    public init() {}

    public mutating func request(_ target: Double, at time: TimeInterval) {
        self.target = target
        requestedAt = time
    }

    public mutating func sample(_ position: Double, seeking: Bool, at time: TimeInterval) -> Double {
        guard let target else { return position }
        // A failed or unsupported seek must not leave the UI pinned indefinitely.
        if (!seeking && abs(position - target) <= 0.5) || time - requestedAt >= 3 {
            self.target = nil
            return position
        }
        return target
    }
}
