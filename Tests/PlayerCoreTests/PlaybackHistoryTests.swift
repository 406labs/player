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

    #if canImport(Darwin)
    // Linux has no bookmark data, so history entries resolve by path there.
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
    #endif

    @Test func cardResolvesShowAndEpisodeAndRestoresTheLastChapter() throws {
        let directory = try temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let historyFile = directory.appendingPathComponent("History.json")
        let store = PlaybackHistoryStore(file: historyFile)
        let media = directory.appendingPathComponent("Northern Lights/Season 2/S02E04.mkv")
        try store.recordOpened(media, position: 1, duration: 200)
        try store.updateProgress(for: media, position: 82, duration: 200, chapterTitle: "Arrival")
        let reopened = PlaybackHistoryStore(file: historyFile)
        try reopened.load()
        let entry = try #require(reopened.entries.first)
        #expect(entry.cardTitle.show == "Northern Lights")
        #expect(entry.cardTitle.episode == "Season 2 · Episode 4")
        #expect(entry.chapterTitle == "Arrival")
        #expect(entry.percent == 41)
        #expect(PlaybackHistoryEntry.search([entry], query: "northern arrival") == [entry])
        try store.recordOpened(directory.appendingPathComponent("TV/Northern.Lights.S02E05.1080p.mkv"), position: 1, duration: 200)
        #expect(store.entries.first?.cardTitle.show == "Northern Lights")
        #expect(store.entries.first?.cardTitle.episode == "Season 2 · Episode 5")
    }

    @Test func cardOmitsGenericEpisodeChapter() {
        var entry = PlaybackHistoryEntry(id: UUID(), url: URL(fileURLWithPath: "/Shows/S01E15.mkv"),
                                         lastPlayed: Date(), position: 12, duration: 100)
        for generic in [nil, "", "  ", "Episode", " EPISODE\n"] {
            entry.chapterTitle = generic
            #expect(entry.cardChapterTitle == nil)
        }
        for title in ["Opening", "Episode Preview"] {
            entry.chapterTitle = title
            #expect(entry.cardChapterTitle == title)
        }
    }

    @Test func foldersFollowMostRecentPlaybackAcrossDatesAndSearch() throws {
        let directory = try temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = PlaybackHistoryStore(file: directory.appendingPathComponent("History.json"))
        let older = directory.appendingPathComponent("A/Season 1/Pilot.mkv")
        let other = directory.appendingPathComponent("B/Season 1/Pilot.mkv")
        let latest = directory.appendingPathComponent("A/Season 1/Episode 2.mkv")
        for (index, url) in [older, other, latest].enumerated() {
            try store.recordOpened(url, position: 10, duration: 100, at: Date(timeIntervalSince1970: Double(index * 86400)))
        }
        let groups = PlaybackHistoryFolder.groups(in: store.entries.reversed(), query: "")
        #expect(groups.map(\.lastPlayed.url) == [latest, other])
        #expect(groups.map { $0.entries.map(\.url) } == [[latest, older], [other]])
        let matches = PlaybackHistoryFolder.groups(in: store.entries, query: "pilot")
        #expect(matches.map(\.id) == groups.map(\.id))
        #expect(matches.map(\.lastPlayed.url) == [latest, other])
        #expect(matches.map { $0.entries.map(\.url) } == [[older], [other]])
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

    @Test func removingAFolderFromFilteredHistoryAlsoRemovesMissingFilesAndPreservesOtherFolders() throws {
        let directory = try temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = PlaybackHistoryStore(file: directory.appendingPathComponent("history.json"))
        let folder = directory.appendingPathComponent("Shows/Season 1", isDirectory: true)
        let other = directory.appendingPathComponent("More Shows/Season 1/Pilot.mkv")
        let nested = folder.appendingPathComponent("Extras/Scene.mkv")
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let pilot = folder.appendingPathComponent("Pilot.mkv")
        try Data("video".utf8).write(to: pilot)
        for url in [other, nested, pilot, folder.appendingPathComponent("No longer here.mkv")] {
            try store.recordOpened(url, position: 7, duration: 40)
        }
        let matches = PlaybackHistoryFolder.groups(in: store.entries, query: "Pilot")
        let group = try #require(matches.first { $0.id == folder.standardizedFileURL })
        #expect(group.entries.count == 1)
        try store.removeFolder(group.id)
        try store.load()
        #expect(Set(store.entries.map(\.url)) == Set([other, nested].map(\.standardizedFileURL)))
        #expect(try Data(contentsOf: pilot) == Data("video".utf8))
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
