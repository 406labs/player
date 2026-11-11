import Foundation

public struct PlaybackHistoryEntry: Codable, Identifiable, Equatable {
    public let id: UUID
    public var url: URL
    public var lastPlayed: Date
    public var position: Double
    public var duration: Double
    var bookmark: Data?

    public var isAvailable: Bool { FileManager.default.isReadableFile(atPath: url.path) }
    public var percent: Int { WatchProgress.percent(position: position, duration: duration) ?? 0 }
    public var isFinished: Bool { duration > 0 && duration - position <= 5 && percent == 100 }

    public static func search(_ entries: [Self], query: String) -> [Self] {
        let search = WordSearch(query)
        guard !search.isEmpty else { return entries }
        return entries.filter {
            search.matches($0.url.deletingPathExtension().lastPathComponent + " " + $0.url.deletingLastPathComponent().lastPathComponent)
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
                if let bookmark = entry.bookmark {
                    var stale = false
                    if let resolved = try? URL(resolvingBookmarkData: bookmark, options: [.withoutUI, .withoutMounting],
                                              relativeTo: nil, bookmarkDataIsStale: &stale), resolved.isFileURL {
                        entry.url = resolved.standardizedFileURL
                        if stale { entry.bookmark = try? resolved.bookmarkData() }
                    }
                }
                guard seen.insert(entry.url.standardizedFileURL.path).inserted else { return nil }
                entry.position = max(0, entry.position); entry.duration = max(0, entry.duration)
                return entry
            }
        entries = Array(entries.prefix(Self.limit))
    }

    public func recordOpened(_ url: URL, position: Double, duration: Double, at date: Date = Date()) throws {
        guard url.isFileURL, position.isFinite, duration.isFinite else { return }
        let url = url.standardizedFileURL
        let existing = entries.first { $0.url.standardizedFileURL == url }
        let entry = PlaybackHistoryEntry(id: existing?.id ?? UUID(), url: url, lastPlayed: date,
            position: max(0, position), duration: max(0, duration), bookmark: try? url.bookmarkData())
        entries.removeAll { $0.url.standardizedFileURL == url }
        entries.insert(entry, at: 0)
        entries = Array(entries.prefix(Self.limit))
        try persist()
    }

    public func updateProgress(for url: URL, position: Double, duration: Double) throws {
        guard position.isFinite, duration.isFinite,
              let index = entries.firstIndex(where: { $0.url.standardizedFileURL == url.standardizedFileURL }) else { return }
        let position = max(0, position), duration = max(0, duration)
        guard entries[index].position != position || entries[index].duration != duration else { return }
        entries[index].position = position; entries[index].duration = duration
        try persist()
    }

    public func remove(_ id: UUID) throws { entries.removeAll { $0.id == id }; try persist() }
    public func clear() throws { entries = []; try persist() }

    private func persist() throws {
        try FileManager.default.createDirectory(at: file.deletingLastPathComponent(), withIntermediateDirectories: true)
        try JSONEncoder().encode(entries).write(to: file, options: .atomic)
    }
}
