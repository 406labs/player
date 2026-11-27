import Foundation

/// Refine an audio boundary only where shared pictures give way to different
/// episode footage. Each input is six seconds of 24 × 16 grayscale frames.
enum IntroVideoBoundary {
    static let rate = 8
    static let radius = 3

    static func correction(target: Data, reference: Data, atStart: Bool) -> Double? {
        let pixels = 24 * 16, count = 2 * radius * rate
        guard target.count == pixels * count, reference.count == target.count else { return nil }
        func distance(_ i: Int, _ j: Int) -> Double {
            // Read from the scene toward the credits at either boundary.
            let a = (atStart ? i : count - 1 - i) * pixels
            let b = (atStart ? j : count - 1 - j) * pixels
            var difference = 0
            for pixel in 0..<pixels { difference += abs(Int(target[a + pixel]) - Int(reference[b + pixel])) }
            return Double(difference) / Double(pixels)
        }
        // Align moving footage inside the opening. Static cards and black
        // frames alone cannot distinguish one time offset from another.
        let interior = 30..<40
        let alignments = (-7...7).map { shift in
            (shift: shift, error: interior.reduce(0.0) { $0 + distance($1, $1 + shift) } / Double(interior.count))
        }
        guard let best = alignments.min(by: { $0.error < $1.error }), best.error <= 8,
              alignments.allSatisfy({ abs($0.shift - best.shift) <= 1 || $0.error > best.error + 2 }) else { return nil }
        let first = max(0, -best.shift)
        let errors = (first..<interior.upperBound).map { distance($0, $0 + best.shift) }
        let transitions = (8...36).filter { i in
            let j = i - first
            guard j >= 3, errors[j-3..<j].allSatisfy({ $0 >= 20 }),
                  errors[j..<j+3].allSatisfy({ $0 <= 10 }) else { return false }
            let inside = errors[j...]
            return inside.filter { $0 <= 12 }.count * 5 >= inside.count * 4
        }
        guard transitions.count == 1 else { return nil }
        let index = atStart ? transitions[0] : count - transitions[0]
        return Double(index) / Double(rate) - Double(radius)
    }
}
