import Foundation
import Testing
@testable import PlayerCore

struct HistoryFolderFilesTests {
    private let root = FileManager.default.temporaryDirectory.appendingPathComponent("folder-files-\(UUID().uuidString)")
    private var folder: URL { root.appendingPathComponent("Show", isDirectory: true) }
    private var records: URL { root.appendingPathComponent("Records", isDirectory: true) }
    private let attribute = "user.test.player.playback"

    private func entry(_ url: URL) -> PlaybackHistoryEntry {
        PlaybackHistoryEntry(id: UUID(), url: url, lastPlayed: Date(), position: 10, duration: 100)
    }

    private func makeEpisodes() throws -> [URL] {
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        // Written out of order so the listing has to sort them.
        let episodes = (1...10).reversed().map { folder.appendingPathComponent("Episode \($0).mkv") }
        for url in episodes { try Data().write(to: url) }
        return episodes.reversed()
    }

    @Test func folderFilesAreListedInNaturalOrderWithTheirRecords() async throws {
        defer { try? FileManager.default.removeItem(at: root) }
        let episodes = try makeEpisodes()
        var finished = PlaybackRecord()
        finished.position = 1500; finished.duration = 1500
        try RecordStore(directory: records, attribute: attribute).save(finished, for: episodes[2])
        let files = try await HistoryFolderFile.load(beside: episodes[0], records: records, attribute: attribute)
        #expect(files.map(\.id.lastPathComponent) == (1...10).map { "Episode \($0).mkv" })
        #expect(files[2].record == finished)
        #expect(files.filter { $0.record != PlaybackRecord() }.map(\.id) == [episodes[2].standardizedFileURL])
    }

    @Test func aHistoryEntryWhoseFileIsGoneComesAfterTheFolderFilesWithoutARecord() async throws {
        defer { try? FileManager.default.removeItem(at: root) }
        let episodes = try makeEpisodes()
        let played = entry(episodes[4]), gone = entry(folder.appendingPathComponent("Episode 11.mkv"))
        let files = try await HistoryFolderFile.load(beside: episodes[0], records: records, attribute: attribute)
        let rows = HistoryFolderFile.rows(files, history: [gone, played])
        #expect(rows.count == 11)
        #expect(rows.map(\.url.lastPathComponent) == (1...11).map { "Episode \($0).mkv" })
        #expect(rows[4].entry == played)
        #expect(rows[4].record != nil)
        #expect(rows[10].entry == gone)
        #expect(rows[10].record == nil)
    }

    @Test func hiddenFilesAndOtherExtensionsAreLeftOut() async throws {
        defer { try? FileManager.default.removeItem(at: root) }
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        for name in ["Episode 1.mkv", ".Episode 2.mkv", "notes.txt", "Episode 1.srt"] {
            try Data().write(to: folder.appendingPathComponent(name))
        }
        let files = try await HistoryFolderFile.load(beside: folder.appendingPathComponent("Episode 1.mkv"),
                                                     records: records, attribute: attribute)
        #expect(files.map(\.id.lastPathComponent) == ["Episode 1.mkv"])
    }

    @Test func anUnreadableFolderThrowsAndExplainsItself() async throws {
        let missing = root.appendingPathComponent("Gone/Episode 1.mkv")
        do {
            _ = try await HistoryFolderFile.load(beside: missing, records: records, attribute: attribute)
            Issue.record("Expected the listing to fail")
        } catch {
            #expect(HistoryFolderFile.readFailure(error) == "Could not read this folder: \(error.localizedDescription)")
        }
    }
}
