import Foundation

public struct SubtitleCue: Identifiable, Equatable, Sendable {
    public let id: Int
    public let start: Double
    public let end: Double
    public let text: String
    public var plainText: String {
        text.replacingOccurrences(of: "<[^>]+>", with: "", options: .regularExpression)
            .replacingOccurrences(of: "&amp;", with: "&").replacingOccurrences(of: "&lt;", with: "<")
            .replacingOccurrences(of: "&gt;", with: ">")
    }

    public init(id: Int, start: Double, end: Double, text: String) {
        self.id = id; self.start = start; self.end = end; self.text = text
    }
}

/// The subtitle's original time maps to video time as: original * rate + offset.
public struct SubtitleSync: Codable, Equatable, Sendable {
    public var offset: Double
    public var rate: Double
    public init(offset: Double = 0, rate: Double = 1) {
        self.offset = offset; self.rate = rate
    }
    public func videoTime(for subtitleTime: Double) -> Double { subtitleTime * rate + offset }
    public static func matching(subtitle: Double, video: Double) -> Self {
        Self(offset: video - subtitle)
    }
    public static func matching(firstSubtitle: Double, firstVideo: Double,
                                secondSubtitle: Double, secondVideo: Double) -> Self? {
        let span = secondSubtitle - firstSubtitle
        guard abs(span) > 1 else { return nil }
        let rate = (secondVideo - firstVideo) / span
        guard rate.isFinite, (0.1...10).contains(rate) else { return nil }
        return Self(offset: firstVideo - firstSubtitle * rate, rate: rate)
    }
}

public enum Subtitles {
    /// Transcript focus follows cue starts, retaining the last line through gaps.
    public static func activeCueIDs(_ cues: [SubtitleCue], at videoTime: Double, sync: SubtitleSync) -> Set<Int> {
        guard videoTime.isFinite, sync.rate > 0 else { return [] }
        let subtitleTime = (videoTime - sync.offset) / sync.rate
        guard let latestStart = cues.lazy.filter({ $0.start <= subtitleTime }).map(\.start).max() else { return [] }
        return Set(cues.lazy.filter { $0.start == latestStart }.map(\.id))
    }

    /// Read common Unicode subtitle files and older Western-language SRT encodings.
    public static func decode(_ data: Data) -> String? {
        if data.starts(with: [0xFF, 0xFE, 0x00, 0x00]) || data.starts(with: [0x00, 0x00, 0xFE, 0xFF]) {
            return String(data: data, encoding: .utf32)
        }
        if data.starts(with: [0xFF, 0xFE]) || data.starts(with: [0xFE, 0xFF]) {
            return String(data: data, encoding: .utf16)
        }
        return String(data: data, encoding: .utf8)
            ?? String(data: data, encoding: .windowsCP1252)
            ?? String(data: data, encoding: .isoLatin1)
    }

    /// Match every search term against visible subtitle text, in any order.
    public static func search(_ cues: [SubtitleCue], query: String) -> [SubtitleCue] {
        let words = normalizedSearchText(query).split(whereSeparator: { $0.isWhitespace }).map(String.init)
        guard !words.isEmpty else { return cues }
        return cues.filter { cue in
            let text = normalizedSearchText(cue.plainText)
            return words.allSatisfy { text.contains($0) }
        }
    }

    private static func normalizedSearchText(_ text: String) -> String {
        text.folding(options: [.caseInsensitive, .diacriticInsensitive], locale: Locale(identifier: "en_US_POSIX"))
            .filter { $0.isLetter || $0.isNumber || $0.isWhitespace }
    }

    public static func parse(_ source: String) -> [SubtitleCue] {
        let source = source.replacingOccurrences(of: "\u{feff}", with: "")
            .replacingOccurrences(of: "\r\n", with: "\n").replacingOccurrences(of: "\r", with: "\n")
            .replacingOccurrences(of: "\n[\t ]+\n", with: "\n\n", options: .regularExpression)
        var cues: [SubtitleCue] = []
        for block in source.components(separatedBy: "\n\n") {
            let lines = block.components(separatedBy: "\n")
            guard let index = lines.firstIndex(where: { $0.contains("-->") }) else { continue }
            let times = lines[index].components(separatedBy: "-->")
            guard times.count == 2, let start = parseTime(times[0]), let end = parseTime(times[1]), end > start else { continue }
            let text = lines.dropFirst(index + 1).joined(separator: "\n").trimmingCharacters(in: .whitespacesAndNewlines)
            guard !text.isEmpty else { continue }
            cues.append(SubtitleCue(id: cues.count, start: start, end: end, text: text))
        }
        return cues
    }

    private static func parseTime(_ raw: String) -> Double? {
        guard let stamp = raw.split(whereSeparator: { $0.isWhitespace }).first else { return nil }
        let components = stamp.replacingOccurrences(of: ",", with: ".").split(separator: ":", omittingEmptySubsequences: false)
        let parts = components.compactMap { Double($0) }
        guard (2...3).contains(parts.count), components.count == parts.count,
              parts.allSatisfy({ $0.isFinite && $0 >= 0 && $0 < 1_000_000 }),
              parts.suffix(2).allSatisfy({ $0 < 60 }) else { return nil }
        return parts.reduce(0) { $0 * 60 + $1 }
    }

    public static func exportSRT(_ cues: [SubtitleCue], sync: SubtitleSync) -> String {
        cues.filter { sync.videoTime(for: $0.end) > 0 }.enumerated().map { index, cue in
            "\(index + 1)\n\(timestamp(max(0, sync.videoTime(for: cue.start)))) --> \(timestamp(max(0, sync.videoTime(for: cue.end))))\n\(cue.text)"
        }.joined(separator: "\n\n") + "\n"
    }

    private static func timestamp(_ seconds: Double) -> String {
        let ms = Int((seconds * 1000).rounded())
        return String(format: "%02d:%02d:%02d,%03d", ms / 3_600_000, ms / 60_000 % 60, ms / 1000 % 60, ms % 1000)
    }
}
