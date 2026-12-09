import Foundation

public struct PlaybackHistoryEntry: Codable, Identifiable, Equatable {
    public let id: UUID
    public var url: URL
    public var lastPlayed: Date
    public var position: Double
    public var duration: Double
    public var chapterTitle: String?
    var bookmark: Data?
    /// Saved timeline bookmarks (unrelated to the file `bookmark` above, which tracks renames).
    public var bookmarkCount: Int?

    public var isAvailable: Bool { FileManager.default.isReadableFile(atPath: url.path) }
    public var percent: Int { WatchProgress.percent(position: position, duration: duration) ?? 0 }
    public var isFinished: Bool { duration > 0 && duration - position <= 5 && percent == 100 }

    public var cardTitle: (show: String, episode: String) {
        let folder = url.deletingLastPathComponent()
        let filename = url.deletingPathExtension().lastPathComponent
        let seasonFolder = folder.lastPathComponent.range(of: #"(?i)^(season|temporada|s)[ ._-]*\d+$"#, options: .regularExpression) != nil
        let name = seasonFolder ? folder.deletingLastPathComponent().lastPathComponent : folder.lastPathComponent
        if let parsed = OpenSubtitlesEpisodeQuery(filename, fallbackTitle: name) {
            return (parsed.title, "Season \(parsed.season) · Episode \(parsed.episode)")
        }
        return (name, filename)
    }

    public var cardChapterTitle: String? {
        guard let title = chapterTitle?.trimmingCharacters(in: .whitespacesAndNewlines),
              !title.isEmpty, title.caseInsensitiveCompare("Episode") != .orderedSame else { return nil }
        return title
    }

    public static func fileTitle(_ url: URL, inShow show: String) -> String {
        let filename = url.deletingPathExtension().lastPathComponent
        guard let parsed = OpenSubtitlesEpisodeQuery(filename, fallbackTitle: show),
              parsed.title.localizedCaseInsensitiveCompare(show) == .orderedSame else { return filename }
        let episode = "Season \(parsed.season) · Episode \(parsed.episode)"
        guard !parsed.suffix.isEmpty else { return episode }
        return "\(episode)  ·  \(parsed.suffix.replacingOccurrences(of: ".", with: " ").replacingOccurrences(of: "_", with: " "))"
    }

    public static func search(_ entries: [Self], query: String) -> [Self] {
        let search = WordSearch(query)
        guard !search.isEmpty else { return entries }
        return entries.filter {
            let title = $0.cardTitle
            return search.matches([$0.url.deletingPathExtension().lastPathComponent, $0.url.deletingLastPathComponent().lastPathComponent,
                                   title.show, title.episode, $0.chapterTitle ?? ""].joined(separator: " "))
        }
    }
}

public struct PlaybackHistoryFolder: Identifiable {
    public let id: URL
    public let lastPlayed: PlaybackHistoryEntry
    public let entries: [PlaybackHistoryEntry]

    /// Search only filters rows. The most recent play still determines each
    /// folder's place in history and which file Continue Watching uses.
    public static func groups(in history: [PlaybackHistoryEntry], query: String) -> [Self] {
        let recent = history.sorted { $0.lastPlayed > $1.lastPlayed }
        let byFolder = Dictionary(grouping: recent) { $0.url.deletingLastPathComponent().standardizedFileURL }
        var seen = Set<URL>()
        return recent.compactMap { entry in
            let folder = entry.url.deletingLastPathComponent().standardizedFileURL
            guard seen.insert(folder).inserted, let entries = byFolder[folder] else { return nil }
            let matches = PlaybackHistoryEntry.search(entries, query: query)
            guard !matches.isEmpty else { return nil }
            return Self(id: folder, lastPlayed: entry, entries: matches)
        }
    }
}

/// Local recent-file index. Removing entries never alters playback records or media.
public final class PlaybackHistoryStore {
    public static let limit = 50
    public private(set) var entries: [PlaybackHistoryEntry] = []
    private let file: URL

    public init(file: URL? = nil) {
        self.file = file ?? FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Player/History.json")
    }

    public func load() throws {
        guard FileManager.default.fileExists(atPath: file.path) else { entries = []; return }
        let decoded = try JSONDecoder().decode([PlaybackHistoryEntry].self, from: Data(contentsOf: file))
        var seen = Set<String>()
        entries = decoded.filter { $0.url.isFileURL && $0.position.isFinite && $0.duration.isFinite }
            .sorted { $0.lastPlayed > $1.lastPlayed }.compactMap { original in
                var entry = original
                #if canImport(Darwin)
                if let bookmark = entry.bookmark {
                    var stale = false
                    if let resolved = try? URL(resolvingBookmarkData: bookmark, options: [.withoutUI, .withoutMounting],
                                              relativeTo: nil, bookmarkDataIsStale: &stale), resolved.isFileURL {
                        entry.url = resolved.standardizedFileURL
                        if stale { entry.bookmark = try? resolved.bookmarkData() }
                    }
                }
                #endif
                guard seen.insert(entry.url.standardizedFileURL.path).inserted else { return nil }
                entry.position = max(0, entry.position); entry.duration = max(0, entry.duration)
                return entry
            }
        entries = Array(entries.prefix(Self.limit))
    }

    /// Bookmarks follow moved files on macOS. Linux has none, so entries resolve by path.
    private static func bookmark(for url: URL) -> Data? {
        #if canImport(Darwin)
        try? url.bookmarkData()
        #else
        nil
        #endif
    }

    public func recordOpened(_ url: URL, position: Double, duration: Double, chapterTitle: String? = nil, at date: Date = Date()) throws {
        guard url.isFileURL, position.isFinite, duration.isFinite else { return }
        let url = url.standardizedFileURL
        let existing = entries.first { $0.url.standardizedFileURL == url }
        let entry = PlaybackHistoryEntry(id: existing?.id ?? UUID(), url: url, lastPlayed: date,
            position: max(0, position), duration: max(0, duration), chapterTitle: chapterTitle, bookmark: Self.bookmark(for: url),
            bookmarkCount: existing?.bookmarkCount)
        entries.removeAll { $0.url.standardizedFileURL == url }
        entries.insert(entry, at: 0)
        entries = Array(entries.prefix(Self.limit))
        try persist()
    }

    public func updateBookmarkCount(for url: URL, count: Int) throws {
        let count = count > 0 ? count : nil
        guard let index = entries.firstIndex(where: { $0.url.standardizedFileURL == url.standardizedFileURL }),
              entries[index].bookmarkCount != count else { return }
        entries[index].bookmarkCount = count
        try persist()
    }

    public func updateProgress(for url: URL, position: Double, duration: Double, chapterTitle: String? = nil) throws {
        guard position.isFinite, duration.isFinite,
              let index = entries.firstIndex(where: { $0.url.standardizedFileURL == url.standardizedFileURL }) else { return }
        let position = max(0, position), duration = max(0, duration)
        guard entries[index].position != position || entries[index].duration != duration || entries[index].chapterTitle != chapterTitle else { return }
        entries[index].chapterTitle = chapterTitle
        entries[index].position = position; entries[index].duration = duration
        try persist()
    }

    public func remove(_ id: UUID) throws { entries.removeAll { $0.id == id }; try persist() }
    public func removeFolder(_ folder: URL) throws {
        let path = folder.standardizedFileURL.path
        let remaining = entries.filter { $0.url.deletingLastPathComponent().standardizedFileURL.path != path }
        try persist(remaining)
        entries = remaining
    }
    public func clear() throws { entries = []; try persist() }

    private func persist(_ updated: [PlaybackHistoryEntry]? = nil) throws {
        try FileManager.default.createDirectory(at: file.deletingLastPathComponent(), withIntermediateDirectories: true)
        try JSONEncoder().encode(updated ?? entries).write(to: file, options: .atomic)
    }
}
