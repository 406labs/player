import Foundation

public struct PlaybackRecord: Codable, Equatable, Sendable {
    public var version = 1
    public var position: Double = 0
    public var duration: Double = 0
    public var subtitleKey: String?
    public var externalSubtitles: [String] = []
    public var syncByTrack: [String: SubtitleSync] = [:]
    public var audioKey: String?
    public var audioDelayByTrack: [String: Double] = [:]
    public var bookmarks: [Bookmark] = []
    public init() {}

    private enum CodingKeys: String, CodingKey {
        case version, position, duration, subtitleKey, externalSubtitles, syncByTrack, audioKey, audioDelayByTrack, bookmarks
    }

    public init(from decoder: Decoder) throws {
        let values = try decoder.container(keyedBy: CodingKeys.self)
        version = try values.decode(Int.self, forKey: .version)
        position = try values.decode(Double.self, forKey: .position)
        duration = try values.decode(Double.self, forKey: .duration)
        subtitleKey = try values.decodeIfPresent(String.self, forKey: .subtitleKey)
        externalSubtitles = try values.decode([String].self, forKey: .externalSubtitles)
        syncByTrack = try values.decode([String: SubtitleSync].self, forKey: .syncByTrack)
        // Preserve records created before audio timing was supported.
        audioKey = try values.decodeIfPresent(String.self, forKey: .audioKey)
        audioDelayByTrack = try values.decodeIfPresent([String: Double].self, forKey: .audioDelayByTrack) ?? [:]
        // Bookmarks were session-only before they were saved with the file.
        bookmarks = BookmarkList(try values.decodeIfPresent([Bookmark].self, forKey: .bookmarks) ?? []).items
    }

    public var resumePosition: Double {
        guard position.isFinite, duration.isFinite, position >= 1, duration > 0, duration - position > 5 else { return 0 }
        return min(position, duration)
    }
}

public enum WatchProgress {
    public static func percent(position: Double, duration: Double) -> Int? {
        guard position.isFinite, duration.isFinite, duration > 0, position >= 0 else { return nil }
        let percent = Int(min(1, position / duration) * 100)
        guard percent > 0 else { return nil }
        return duration - position <= 5 ? 100 : percent
    }

    public static func merging(comment: String, percent: Int) -> String {
        let normalized = comment.replacingOccurrences(of: "\r\n", with: "\n").replacingOccurrences(of: "\r", with: "\n")
        var kept = normalized.components(separatedBy: "\n").filter { line in
            if line.hasPrefix("last-seen: ") { return false }
            return line.range(of: #"^[0-9]{1,3}%$"#, options: .regularExpression) == nil
        }
        while kept.first == "" { kept.removeFirst() }
        return (["\(min(100, max(0, percent)))%"] + kept).joined(separator: "\n")
    }
}
