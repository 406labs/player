import Foundation
import Testing
@testable import PlayerCore

struct PlaybackHistoryTests {
    private func temporaryDirectory() throws -> URL {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        return directory
    }

    @Test func recentFilesDeduplicateAndProgressDoesNotReorder() throws {
        let directory = try temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = PlaybackHistoryStore(file: directory.appendingPathComponent("History.json"))
        try store.load()
        #expect(store.entries.isEmpty)
        let first = directory.appendingPathComponent("First.mkv"), second = directory.appendingPathComponent("Second.mkv")
        try Data().write(to: first); try Data().write(to: second)
        try store.recordOpened(first, position: 5, duration: 100, at: Date(timeIntervalSince1970: 10))
        let firstID = try #require(store.entries.first?.id)
        try store.recordOpened(second, position: 0, duration: 200, at: Date(timeIntervalSince1970: 20))
        try store.updateProgress(for: first, position: 42, duration: 100)
        #expect(store.entries.map(\.url) == [second, first])
        #expect(store.entries[1].percent == 42)
        try store.recordOpened(first, position: 42, duration: 100, at: Date(timeIntervalSince1970: 30))
        #expect(store.entries.map(\.url) == [first, second])
        #expect(store.entries[0].id == firstID)
        let reopened = PlaybackHistoryStore(file: directory.appendingPathComponent("History.json"))
        try reopened.load()
        #expect(reopened.entries.map(\.id) == store.entries.map(\.id))
        #expect(reopened.entries[0].position == 42)
    }

    @Test func bookmarksFollowRenamedMedia() throws {
        let directory = try temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let file = directory.appendingPathComponent("Old.mkv"), moved = directory.appendingPathComponent("New.mkv")
        try Data().write(to: file)
        let store = PlaybackHistoryStore(file: directory.appendingPathComponent("History.json"))
        try store.recordOpened(file, position: 20, duration: 100)
        try FileManager.default.moveItem(at: file, to: moved)
        try store.load()
        #expect(store.entries.first?.url.resolvingSymlinksInPath() == moved.resolvingSymlinksInPath())
        #expect(store.entries.first?.isAvailable == true)
    }

    @Test func historyIsBoundedAndMissingFilesRemainRemovable() throws {
        let directory = try temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = PlaybackHistoryStore(file: directory.appendingPathComponent("History.json"))
        for index in 0..<55 {
            try store.recordOpened(directory.appendingPathComponent("\(index).mkv"), position: 0, duration: 100,
                                   at: Date(timeIntervalSince1970: Double(index)))
        }
        try store.load()
        #expect(store.entries.count == 50)
        #expect(store.entries.first?.url.lastPathComponent == "54.mkv")
        #expect(store.entries.last?.url.lastPathComponent == "5.mkv")
        #expect(store.entries.first?.isAvailable == false)
        try store.remove(store.entries[0].id)
        #expect(store.entries.count == 49)
    }

    @Test func clearingHistoryKeepsMediaAndSavedTiming() throws {
        let directory = try temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let media = directory.appendingPathComponent("Episode.mkv")
        try Data("media".utf8).write(to: media)
        let records = RecordStore(directory: directory.appendingPathComponent("records"))
        var record = PlaybackRecord(); record.position = 96; record.duration = 100
        record.syncByTrack["English"] = SubtitleSync(offset: 0.4)
        try records.save(record, for: media)
        let history = PlaybackHistoryStore(file: directory.appendingPathComponent("History.json"))
        try history.recordOpened(media, position: record.position, duration: record.duration)
        #expect(history.entries.first?.isFinished == true)
        try history.clear(); try history.load()
        #expect(history.entries.isEmpty)
        #expect(try Data(contentsOf: media) == Data("media".utf8))
        #expect(records.load(for: media) == record)
    }
}
