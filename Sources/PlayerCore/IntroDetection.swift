import Foundation

public enum EpisodeSegmentKind: String, Codable, CaseIterable, Sendable {
    case intro, outro
    public var title: String { self == .intro ? "Intro" : "Outro" }
    public var scanSeconds: Double { self == .intro ? 900 : 600 }
    public func scanStart(duration: Double) -> Double { self == .intro ? 0 : max(duration / 2, duration - scanSeconds) }
}

public struct IntroInterval: Codable, Equatable, Sendable {
    public var start: Double
    public var end: Double
    public init(start: Double, end: Double) { self.start = start; self.end = end }
    public func isValid(duration: Double) -> Bool {
        start.isFinite && end.isFinite && duration.isFinite && start >= 0 && end > start && end <= duration
    }
    public func contains(_ time: Double) -> Bool { time >= start && time < end }
    var length: Double { end - start }
    func agrees(with other: Self) -> Bool { abs(start - other.start) <= 3 && abs(end - other.end) <= 3 }
    func enclosesInset(_ other: Self) -> Bool {
        length > other.length + 3 && start <= other.start && end >= other.end
    }
}

/// Only explicit episode naming establishes an automatic group.
public struct IntroEpisode: Equatable {
    public let group: String
    public let number: Int
    public init?(filename: String) {
        let name = URL(fileURLWithPath: filename).deletingPathExtension().lastPathComponent
            .replacingOccurrences(of: #"\[[^\]]*\]"#, with: "", options: .regularExpression)
        let patterns = [#"(?i)^(.+?)[ ._-]+s(\d{1,2})e(\d{1,3})(?!\d|e\d|[-+]\d)"#,
                        #"(?i)^(.+?)[ ._-]+s(\d{1,2})[ ._-]+(?:episode|episodio)[ ._-]+(\d{1,3})(?!\d|[-+]\d)"#,
                        #"(?i)^(.+?)[ ._-]+(\d{1,2})x(\d{1,3})(?!\d|[-+]\d)"#,
                        #"(?i)^(.+?)\s+-\s+()(\d{1,3})(?:\s|$)"#]
        for pattern in patterns {
            guard let regex = try? NSRegularExpression(pattern: pattern),
                  let match = regex.firstMatch(in: name, range: NSRange(name.startIndex..., in: name)),
                  let titleRange = Range(match.range(at: 1), in: name),
                  let seasonRange = Range(match.range(at: 2), in: name),
                  let episodeRange = Range(match.range(at: 3), in: name),
                  let episode = Int(name[episodeRange]), episode > 0 else { continue }
            let title = name[titleRange].lowercased().replacingOccurrences(of: #"[\W_]+"#, with: " ", options: .regularExpression)
                .trimmingCharacters(in: .whitespaces)
            guard !title.isEmpty else { return nil }
            group = "\(title)|\(Int(name[seasonRange]) ?? 1)"; number = episode
            return
        }
        return nil
    }
}

public enum IntroDetection {
    /// These openings qualify for a strong pair but need the shorter recovery window.
    static let shortOpening = 28.0..<40.0
    /// Reject copies/re-encodes as independent evidence, even with unrelated names.
    /// Whole-window agreement differs from a short shared opening or ending.
    public static func sameRecording(_ a: [UInt32], _ b: [UInt32]) -> Bool {
        guard min(a.count, b.count) > 180 else { return false }
        for offset in -96...96 {
            let lower = max(0, offset), upper = min(a.count, b.count + offset)
            guard Double(upper - lower) >= Double(max(a.count, b.count)) * 0.85 else { continue }
            let samples = (upper - lower + 7) / 8
            let allowedMisses = samples / 10
            var misses = 0
            for index in stride(from: lower, to: upper, by: 8) {
                if (a[index] ^ b[index - offset]).nonzeroBitCount > 8 { misses += 1 }
                if misses > allowedMisses { break }
            }
            if misses <= allowedMisses { return true }
        }
        return false
    }
    // Chromaprint algorithm 2: 1365-sample hop at 11025 Hz; its filters
    // cover ~2.6 seconds. Map items to the center of that support so matching
    // windows that straddle a transition do not skip into the following scene.
    public static let step = 1365.0 / 11025
    public static let delay = (19 * 1365.0 + 2731) / 11025
    public static let scanSeconds: Double = 900

    public static func chapter(_ chapters: [(title: String, time: Double)], duration: Double, kind: EpisodeSegmentKind = .intro) -> IntroInterval? {
        let names: Set<String> = kind == .intro ? ["intro", "opening", "op", "opening credits", "opening theme"]
            : ["outro", "ending", "ed", "credits", "end credits", "ending credits", "ending theme", "closing credits"]
        var candidates: [IntroInterval] = []
        for (index, chapter) in chapters.enumerated() {
            guard names.contains(chapter.title.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()) else { continue }
            guard index + 1 < chapters.count || kind == .outro else { continue }
            let interval = IntroInterval(start: chapter.time, end: index + 1 < chapters.count ? chapters[index + 1].time : duration)
            let inWindow = kind == .intro ? interval.start < min(scanSeconds, duration / 2)
                : interval.start >= kind.scanStart(duration: duration)
            if interval.isValid(duration: duration), interval.end - interval.start <= (kind == .intro ? 240 : 600),
               inWindow { candidates.append(interval) }
        }
        return candidates.count == 1 ? candidates[0] : nil
    }

    /// Match fingerprints by candidate time offsets, then verify bit distances
    /// across the entire segment. Short logos, silence, and scan-edge fragments
    /// cannot establish an opening. This runs on the analysis queue.
    public static func matches(_ a: [UInt32], _ b: [UInt32], kind: EpisodeSegmentKind = .intro,
                               endTimes: (Double, Double)? = nil, strongOnly: Bool = false) -> [IntroInterval] {
        guard a.count > 180, b.count > 180 else { return [] }
        let offsets = candidateOffsets(a, b, limit: 12)
        var results: [IntroInterval] = []
        for offset in offsets {
            let lower = max(0, offset), upper = min(a.count, b.count + offset)
            guard upper - lower > 180 else { continue }
            var first: Int?, last = 0
            func appendRun(terminalEnd: Double? = nil) {
                guard let runStart = first, terminalEnd != nil || last < upper - 9 else { return }
                // A few isolated similar words can extend a match into the
                // preceding scene. Anchor both boundaries with a stable run.
                let distances = (runStart...last).map { (a[$0] ^ b[$0 - offset]).nonzeroBitCount }
                guard distances.count >= 8 else { return }
                let windows = 0...(distances.count - 8)
                guard let firstWindow = windows.first(where: { distances[$0..<($0 + 8)].allSatisfy { $0 <= 8 } }),
                      let lastWindow = windows.reversed().first(where: { distances[$0..<($0 + 8)].allSatisfy { $0 <= 8 } }) else { return }
                let first = runStart + firstWindow, last = runStart + lastWindow + 7
                guard terminalEnd == nil || last >= upper - 9 else { return }
                // Tail scans must establish a start, not start in mid-song.
                guard kind == .intro || first > lower + 8 else { return }
                let length = Double(last - first + 1) * step
                guard (20...(kind == .intro ? 180.0 : 300.0)).contains(length) else { return }
                let words = a[first...last]
                guard Set(words).count > 50 else { return }
                let distance = (first...last).reduce(0) { $0 + (a[$1] ^ b[$1 - offset]).nonzeroBitCount }
                guard Double(distance) / Double(words.count) < 6 else { return }
                if strongOnly {
                    let close = (first...last).filter { (a[$0] ^ b[$0 - offset]).nonzeroBitCount <= 4 }.count
                    guard length >= 28, Set(words).count >= 150,
                          Double(distance) / Double(words.count) <= 2,
                          Double(close) / Double(words.count) >= 0.98,
                          min(a.count, b.count) - words.count >= Int(15 / step) else { return }
                }
                let interval = IntroInterval(start: Double(first) * step + delay / 2,
                                             end: terminalEnd ?? Double(last + 1) * step + delay / 2)
                if !results.contains(where: { abs($0.start - interval.start) < 3 && abs($0.end - interval.end) < 3 }) {
                    results.append(interval)
                }
            }
            for i in lower..<upper {
                if (a[i] ^ b[i - offset]).nonzeroBitCount <= 8 {
                    if first == nil { first = i }
                    last = i
                } else if first != nil && i - last > 8 {
                    appendRun(); first = nil
                }
            }
            // Only matching physical file ends establish a terminal outro.
            // Intro scan limits and a shorter reference are not end boundaries.
            if kind == .outro, let ends = endTimes, last >= upper - 9,
               upper >= a.count - 8, upper - offset >= b.count - 8,
               abs(ends.0 - (Double(a.count) * step + delay)) <= 3,
               abs(ends.1 - (Double(b.count) * step + delay)) <= 3,
               abs(ends.0 - ends.1 - Double(offset) * step) <= 3 {
                appendRun(terminalEnd: ends.0)
            }
        }
        // Repeated musical phrases can align at several offsets, yielding a
        // short match inside an already verified full opening. These are the
        // same candidate, not separate footage that makes consensus ambiguous.
        return results.filter { candidate in
            !results.contains { other in
                other.end - other.start > candidate.end - candidate.start + 3 &&
                other.start <= candidate.start + 3 && other.end >= candidate.end - 3
            }
        }.sorted { $0.start < $1.start }
    }

    private static func candidateOffsets(_ a: [UInt32], _ b: [UInt32], limit: Int) -> [Int] {
        var index: [UInt32: [Int]] = [:]
        for (j, word) in b.enumerated() {
            for key in [word & 65535, (word >> 16) | 65536] {
                // Highly repetitive values (silence/tones) provide no useful alignment.
                if index[key, default: []].count < 40 { index[key, default: []].append(j) }
            }
        }
        var votes: [Int: Int] = [:]
        for i in stride(from: 0, to: a.count, by: 3) {
            for key in [a[i] & 65535, (a[i] >> 16) | 65536] {
                let positions = index[key] ?? []
                guard positions.count < 40 else { continue }
                for j in positions { votes[i - j, default: 0] += 1 }
            }
        }
        return votes.sorted { $0.value == $1.value ? $0.key < $1.key : $0.value > $1.value }.prefix(limit).map(\.key)
    }

    /// A known segment can survive noisier audio without rediscovering its
    /// boundaries from short runs. This is only for independently confirmed
    /// templates: every part of the entire sequence must align, including its
    /// edges, and a second plausible occurrence makes the result ambiguous.
    static func matchConfirmed(_ a: [UInt32], _ b: [UInt32], interval: IntroInterval, kind: EpisodeSegmentKind = .intro) -> IntroInterval? {
        let minimum = kind == .intro ? shortOpening.lowerBound : 40.0
        guard interval.start.isFinite, interval.end.isFinite, interval.start >= 0,
              (minimum...300).contains(interval.end - interval.start),
              interval.end <= Double(b.count) * step + delay + 3 else { return nil }
        let first = max(0, Int(((interval.start - delay / 2) / step).rounded()))
        let last = min(b.count, Int(((interval.end - delay / 2) / step).rounded()))
        guard first < last, last - first >= Int((minimum - 2) / step), Set(b[first..<last]).count >= 150 else { return nil }
        var candidates: [(interval: IntroInterval, distance: Double)] = []
        for offset in candidateOffsets(a, b, limit: 24) {
            guard first + offset >= 0, last + offset <= a.count else { continue }
            let distances = (first..<last).map { (a[$0 + offset] ^ b[$0]).nonzeroBitCount }
            let mean = Double(distances.reduce(0, +)) / Double(distances.count)
            guard mean <= 7.5,
                  Double(distances.filter { $0 <= 10 }.count) / Double(distances.count) >= 0.9,
                  Double(distances.filter { $0 <= 12 }.count) / Double(distances.count) >= 0.95 else { continue }
            func close(_ range: Range<Int>) -> Bool {
                Double(distances[range].reduce(0, +)) / Double(range.count) <= 9.5
            }
            let edge = min(distances.count, Int(5 / step)), block = Int(8 / step)
            guard close(0..<edge), close((distances.count - edge)..<distances.count),
                  stride(from: 0, to: distances.count, by: block).allSatisfy({ close($0..<min($0 + block, distances.count)) }) else { continue }
            let shift = Double(offset) * step
            candidates.append((IntroInterval(start: interval.start + shift, end: interval.end + shift), mean))
        }
        guard let best = candidates.min(by: { $0.distance < $1.distance }),
              candidates.allSatisfy({ abs($0.interval.start - best.interval.start) <= 3 }) else { return nil }
        return best.interval
    }

    /// One reference suffices only for near-identical audio with one candidate
    /// in each direction. Check ambiguity before applying the stricter score.
    public static func strongPair(_ a: [UInt32], _ b: [UInt32], kind: EpisodeSegmentKind = .intro,
                                  endTimes: (Double, Double)? = nil) -> (primary: IntroInterval, reference: IntroInterval)? {
        func agrees(_ a: IntroInterval, _ b: IntroInterval) -> Bool {
            abs(a.start - b.start) <= 3 && abs(a.end - b.end) <= 3
        }
        guard !sameRecording(a, b), let fullForward = matches(a, b, kind: kind, endTimes: endTimes).only,
              let forward = matches(a, b, kind: kind, endTimes: endTimes, strongOnly: true).only,
              agrees(fullForward, forward) else { return nil }
        let reversedEnds = endTimes.map { ($0.1, $0.0) }
        guard let fullReverse = matches(b, a, kind: kind, endTimes: reversedEnds).only,
              let reverse = matches(b, a, kind: kind, endTimes: reversedEnds, strongOnly: true).only,
              agrees(fullReverse, reverse) else { return nil }
        return (forward, reverse)
    }

    /// Two distinct reference episodes must agree. Multiple shared segments are
    /// ambiguous (e.g. a recurring scene plus an opening), so offer neither.
    public static func consensus(_ references: [[IntroInterval]]) -> IntroInterval? {
        var agreed: [IntroInterval] = []
        for i in references.indices {
            for j in references.indices where j > i {
                for a in references[i] {
                    for b in references[j] where abs(a.start - b.start) <= 3 && abs(a.end - b.end) <= 3 {
                        let interval = IntroInterval(start: max(a.start, b.start), end: min(a.end, b.end))
                        if !agreed.contains(where: { abs($0.start - interval.start) <= 3 && abs($0.end - interval.end) <= 3 }) {
                            agreed.append(interval)
                        }
                    }
                }
            }
        }
        return agreed.count == 1 ? agreed[0] : nil
    }
}

private extension Array {
    var only: Element? { count == 1 ? first : nil }
}
