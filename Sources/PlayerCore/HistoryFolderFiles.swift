import Foundation

/// A playable file beside a history entry, with its saved playback record.
public struct HistoryFolderFile: Identifiable, Sendable {
    public let id: URL
    public let record: PlaybackRecord

    /// Lists the folder's media in natural order, reading records from the platform's record store.
    public static func load(beside anchor: URL, records: URL, attribute: String) async throws -> [Self] {
        let store = RecordStore(directory: records, attribute: attribute)
        return try FolderQueue(current: anchor).files.map { url in
            try Task.checkCancellation()
            return Self(id: url, record: store.load(for: url))
        }
    }

    public static func readFailure(_ error: Error) -> String {
        "Could not read this folder: \(error.localizedDescription)"
    }

    /// One row of a folder's file list: a folder file, or a history entry whose file is missing.
    public struct Row: Identifiable {
        public enum ID: Hashable { case file(URL), missing(UUID) }
        public let id: ID
        public let url: URL
        public let entry: PlaybackHistoryEntry?
        public let record: PlaybackRecord?
    }

    /// The folder files with their history entries, then the history entries whose file is gone,
    /// so disconnected or moved files can still be removed from history.
    public static func rows(_ files: [Self], history: [PlaybackHistoryEntry]) -> [Row] {
        let entries = Dictionary(grouping: history, by: { $0.url.standardizedFileURL })
        let present = Set(files.map(\.id))
        return files.map { Row(id: .file($0.id), url: $0.id, entry: entries[$0.id]?.first, record: $0.record) }
            + history.filter { !present.contains($0.url.standardizedFileURL) }
                .map { Row(id: .missing($0.id), url: $0.url, entry: $0, record: nil) }
    }
}
