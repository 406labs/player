import Foundation

public enum PlaybackNavigation {
    /// Seconds, mm:ss, or hh:mm:ss. Reject ambiguous or invalid fields.
    public static func time(_ input: String) -> Double? {
        let parts = input.trimmingCharacters(in: .whitespacesAndNewlines).split(separator: ":", omittingEmptySubsequences: false)
        guard (1...3).contains(parts.count), parts.allSatisfy({ !$0.isEmpty && $0.allSatisfy { $0.isNumber || $0 == "." } }) else { return nil }
        let values = parts.compactMap { Double($0) }
        guard values.count == parts.count, values.allSatisfy({ $0.isFinite && $0 >= 0 }),
              values.dropLast().allSatisfy({ $0.rounded() == $0 }),
              (parts.count == 1 || values.dropFirst().allSatisfy({ $0 < 60 })) else { return nil }
        let result = values.reduce(0) { $0 * 60 + $1 }
        return result.isFinite ? result : nil
    }
}
