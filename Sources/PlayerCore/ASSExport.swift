import Foundation

public enum ASSExport {
    public enum ExportError: LocalizedError {
        case invalid
        public var errorDescription: String? { "The subtitle file has an invalid ASS/SSA event format or timestamp." }
    }
    /// Keep script metadata, styles, drawings, dialogue text, and override tags.
    public static func retime(_ source: String, sync: SubtitleSync) throws -> String {
        guard sync.rate.isFinite, sync.rate > 0, sync.offset.isFinite else { throw ExportError.invalid }
        let newline = source.contains("\r\n") ? "\r\n" : source.contains("\r") && !source.contains("\n") ? "\r" : "\n"
        var inEvents = false, format: [String] = [], found = false
        var result: [String] = []
        for line in source.components(separatedBy: newline) {
            let trimmed = line.trimmingCharacters(in: .whitespacesAndNewlines).replacingOccurrences(of: "\u{feff}", with: "")
            if trimmed.hasPrefix("[") { inEvents = trimmed.lowercased() == "[events]" }
            if inEvents, trimmed.lowercased().hasPrefix("format:") {
                format = trimmed.dropFirst(7).components(separatedBy: ",").map { $0.trimmingCharacters(in: .whitespaces).lowercased() }
            }
            if inEvents, trimmed.lowercased().hasPrefix("dialogue:") || trimmed.lowercased().hasPrefix("comment:") {
                guard let colon = line.firstIndex(of: ":"), let startIndex = format.firstIndex(of: "start"),
                      let endIndex = format.firstIndex(of: "end"), format.last == "text" else { throw ExportError.invalid }
                var fields = line[line.index(after: colon)...].split(separator: ",", maxSplits: format.count - 1, omittingEmptySubsequences: false).map(String.init)
                guard fields.count == format.count, let start = PlaybackNavigation.time(fields[startIndex]),
                      let end = PlaybackNavigation.time(fields[endIndex]), end > start else { throw ExportError.invalid }
                found = true
                let shiftedStart = sync.videoTime(for: start), shiftedEnd = sync.videoTime(for: end, cueStart: start)
                if shiftedEnd <= 0 { continue }
                guard shiftedEnd < 360_000_000, shiftedStart.isFinite else { throw ExportError.invalid }
                fields[startIndex] = stamp(max(0, shiftedStart))
                fields[endIndex] = stamp(max(max(0, shiftedStart) + 0.01, shiftedEnd))
                if sync.rate != 1 { fields[fields.count - 1] = scaleEffects(fields.last!, rate: sync.rate) }
                result.append(String(line[...colon]) + fields.joined(separator: ","))
            } else { result.append(line) }
        }
        guard found else { throw ExportError.invalid }
        return result.joined(separator: newline)
    }
    private static func stamp(_ seconds: Double) -> String {
        let t = Int((seconds * 100).rounded())
        return String(format: "%d:%02d:%02d.%02d", t / 360000, t / 6000 % 60, t / 100 % 60, t % 100)
    }
    private static func scaleEffects(_ text: String, rate: Double) -> String {
        // Only override blocks contain timing commands; plain dialogue stays verbatim.
        let blocks = try! NSRegularExpression(pattern: #"\{[^}]*\}"#)
        var output = text
        for block in blocks.matches(in: text, range: NSRange(text.startIndex..., in: text)).reversed() {
            guard let range = Range(block.range, in: output) else { continue }
            var body = String(output[range])
            let rules: [(String, [Int])] = [
                (#"\\(?:k|K|kf|ko|kt)(\d+)"#, [1]),
                (#"\\fad\((\d+),(\d+)\)"#, [1,2]),
                (#"\\fade\([^,]+,[^,]+,[^,]+,(\d+),(\d+),(\d+),(\d+)\)"#, [1,2,3,4]),
                (#"\\move\([^,]+,[^,]+,[^,]+,[^,]+,(\d+),(\d+)\)"#, [1,2]),
                (#"\\t\((\d+),(\d+),"#, [1,2])
            ]
            for (pattern, groups) in rules {
                let expression = try! NSRegularExpression(pattern: pattern)
                for match in expression.matches(in: body, range: NSRange(body.startIndex..., in: body)).reversed() {
                    for group in groups.reversed() {
                        if let r = Range(match.range(at: group), in: body), let number = Double(body[r]) {
                            let scaled = (number * rate).rounded()
                            if scaled.isFinite && abs(scaled) < Double(Int.max) { body.replaceSubrange(r, with: String(Int(scaled))) }
                        }
                    }
                }
            }
            output.replaceSubrange(range, with: body)
        }
        return output
    }
}
