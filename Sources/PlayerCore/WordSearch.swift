import Foundation

/// Matches all space-separated terms in any order, including partial words.
public struct WordSearch {
    private let words: [String]
    public var isEmpty: Bool { words.isEmpty }

    public init(_ query: String) {
        words = Self.normalize(query).split(whereSeparator: { $0.isWhitespace }).map(String.init)
    }

    public func matches(_ text: String) -> Bool {
        let normalized = Self.normalize(text)
        return words.allSatisfy { normalized.contains($0) }
    }

    private static func normalize(_ text: String) -> String {
        text.folding(options: [.caseInsensitive, .diacriticInsensitive], locale: Locale(identifier: "en_US_POSIX"))
            .filter { $0.isLetter || $0.isNumber || $0.isWhitespace }
    }
}
