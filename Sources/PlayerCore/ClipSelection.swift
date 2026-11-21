import Foundation

public struct ClipSelection: Equatable {
    public enum Edge { case start, end }
    public let duration: Double
    public private(set) var start: Double
    public private(set) var end: Double
    public var length: Double { end - start }
    public init?(start: Double, end: Double, duration: Double) {
        guard duration.isFinite, start.isFinite, end.isFinite, duration > 0,
              start >= 0, end > start, end <= duration else { return nil }
        self.start = start; self.end = end; self.duration = duration
    }
    public mutating func set(_ edge: Edge, to time: Double, step: Double) {
        guard time.isFinite, step.isFinite, step > 0 else { return }
        let gap = min(step, duration), snapped = (time / step).rounded() * step
        switch edge {
        case .start: start = max(0, min(end - gap, snapped))
        case .end: end = min(duration, max(start + gap, snapped))
        }
    }
    public mutating func move(by delta: Double) {
        guard delta.isFinite else { return }
        let offset = min(duration - end, max(-start, delta))
        start += offset; end += offset
    }
    public func viewport(span: Double? = nil, center: Double? = nil) -> ClosedRange<Double> {
        let width = min(duration, max(min(1, duration), span ?? max(10, length * 1.8)))
        let lower = max(0, min(duration - width, (center ?? (start + end) / 2) - width / 2))
        return lower...(lower + width)
    }
    public static func timestamp(_ time: Double) -> String {
        guard time.isFinite, time >= 0, time < 1_000_000_000 else { return "00:00.000" }
        let ms = Int((time * 1000 + 0.00001).rounded(.down))
        if ms >= 3_600_000 {
            return String(format: "%02d:%02d:%02d.%03d", ms / 3_600_000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000)
        }
        return String(format: "%02d:%02d.%03d", ms / 60000, ms / 1000 % 60, ms % 1000)
    }
}
