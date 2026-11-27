import Foundation
import Testing
@testable import PlayerCore

struct BookmarkTests {
    private func list(_ times: Double...) -> BookmarkList {
        var list = BookmarkList()
        for time in times { list.add(time, duration: 100) }
        return list
    }

    @Test func addingKeepsTimeOrderAndRejectsInvalidTimes() {
        var bookmarks = list(12, 2, 6)
        #expect(bookmarks.times == [2, 6, 12])
        for invalid in [-1, Double.nan, Double.infinity, 100.5] {
            #expect(bookmarks.add(invalid, duration: 100) == .invalid)
        }
        #expect(bookmarks.add(5, duration: 0) == .invalid)
        #expect(bookmarks.add(0, duration: 100) == .added(Bookmark(time: 0)))
        #expect(bookmarks.add(100, duration: 100) == .added(Bookmark(time: 100)))
        #expect(bookmarks.times == [0, 2, 6, 12, 100])
    }

    @Test func nearbyTimesAreOneBookmarkAndOnlyTypedLabelsReplace() {
        var bookmarks = BookmarkList()
        bookmarks.add(6, label: "First line", duration: 100)
        #expect(bookmarks.add(6.05, label: "Another cue", duration: 100) == .existing(Bookmark(time: 6, label: "First line"), relabeled: false))
        #expect(bookmarks.add(6.05, label: " The  reveal\n", explicitLabel: true, duration: 100)
                == .existing(Bookmark(time: 6, label: "The reveal"), relabeled: true))
        #expect(bookmarks.add(6, label: nil, explicitLabel: true, duration: 100) == .existing(Bookmark(time: 6, label: "The reveal"), relabeled: false))
        #expect(bookmarks.items == [Bookmark(time: 6, label: "The reveal")])
    }

    @Test func labelsAreOneShortLine() {
        #expect(Bookmark.cleaned("  \n ") == nil)
        #expect(Bookmark.cleaned("- Hello.\n- Goodbye.") == "- Hello. - Goodbye.")
        let long = Bookmark.cleaned(String(repeating: "word ", count: 40))
        #expect(long?.count == 80 || long?.count == 79)
        #expect(long?.hasSuffix("…") == true)
    }

    @Test func previousReturnsToABookmarkJustBehindThePlayhead() {
        // Previously anything within three seconds was skipped.
        #expect(list(60).previous(before: 62)?.time == 60)
        #expect(list(10, 12).previous(before: 11.5)?.time == 10)
    }

    @Test func previousReachesBookmarksCloserThanTheGraceWindow() {
        let bookmarks = list(2, 10, 12)
        #expect(bookmarks.previous(before: 12, visited: 12)?.time == 10)
        #expect(bookmarks.previous(before: 10, visited: 10)?.time == 2)
        #expect(bookmarks.previous(before: 2, visited: 2) == nil)
    }

    @Test func previousSkipsTheBookmarkJustVisitedWhilePlaybackContinues() {
        let bookmarks = list(6, 12)
        #expect(bookmarks.previous(before: 12.6, visited: 12)?.time == 6)
        #expect(bookmarks.previous(before: 14.9, visited: 12)?.time == 6)
        // After the grace window, or with no recent jump, Previous replays the bookmark.
        #expect(bookmarks.previous(before: 15.5, visited: 12)?.time == 12)
        #expect(bookmarks.previous(before: 12.6)?.time == 12)
        #expect(bookmarks.previous(before: 7, visited: 12)?.time == 6)
    }

    @Test func nextDoesNotRepeatTheCurrentBookmarkOrWrap() {
        let bookmarks = list(2, 6, 12)
        #expect(bookmarks.next(after: 0)?.time == 2)
        #expect(bookmarks.next(after: 6)?.time == 12)
        #expect(bookmarks.next(after: 6.04)?.time == 12)
        #expect(bookmarks.next(after: 12) == nil)
        #expect(BookmarkList().next(after: 0) == nil)
    }

    @Test func removingAndRestoring() {
        var bookmarks = list(2, 6, 12)
        #expect(bookmarks.nearest(to: 7.5, within: 3)?.time == 6)
        #expect(bookmarks.nearest(to: 9.5, within: 3)?.time == 12)
        #expect(bookmarks.nearest(to: 50, within: 3) == nil)
        #expect(bookmarks.remove(at: 6.05)?.time == 6)
        #expect(bookmarks.remove(at: 6) == nil)
        #expect(bookmarks.times == [2, 12])
        bookmarks.add(8, duration: 100)
        let removed = bookmarks.removeAll()
        #expect(bookmarks.isEmpty && removed.map(\.time) == [2, 8, 12])
        bookmarks.add(8.02, duration: 100); bookmarks.add(20, duration: 100)
        bookmarks.restore(removed)
        #expect(bookmarks.times == [2, 8.02, 12, 20])
    }

    @Test func surroundingBookmarksBoundAClip() {
        let bookmarks = list(10, 20, 30)
        #expect(bookmarks.surrounding(5) == nil)
        #expect(bookmarks.surrounding(35) == nil)
        let pair = bookmarks.surrounding(20)
        #expect(pair?.start.time == 20 && pair?.end.time == 30)
        #expect(bookmarks.surrounding(19.9)?.start.time == 10)
    }

    @Test func fractionsDistinguishBookmarksInTheSameSecond() {
        let bookmarks = list(65.2, 65.9, 70)
        #expect(bookmarks.needsFraction(65.2) && bookmarks.needsFraction(65.9))
        #expect(!bookmarks.needsFraction(70))
    }

    @Test func recordsSaveBookmarksAndOlderRecordsStillLoad() throws {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: directory) }
        let media = directory.appendingPathComponent("Episode.mkv")
        try Data().write(to: media)
        let store = RecordStore(directory: directory.appendingPathComponent("Records"))
        var record = PlaybackRecord(); record.position = 42; record.duration = 100
        record.bookmarks = [Bookmark(time: 6, label: "Opening line"), Bookmark(time: 12)]
        try store.save(record, for: media)
        #expect(store.load(for: media).bookmarks == record.bookmarks)

        let old = #"{"version":1,"position":5,"duration":100,"externalSubtitles":[],"syncByTrack":{}}"#
        #expect(try JSONDecoder().decode(PlaybackRecord.self, from: Data(old.utf8)).bookmarks.isEmpty)
        let unordered = #"{"version":1,"position":5,"duration":100,"externalSubtitles":[],"syncByTrack":{},"bookmarks":[{"time":12},{"time":-4},{"time":6,"label":"A"},{"time":6.03}]}"#
        #expect(try JSONDecoder().decode(PlaybackRecord.self, from: Data(unordered.utf8)).bookmarks
                == [Bookmark(time: 6, label: "A"), Bookmark(time: 12)])
    }

    @Test func historyRemembersHowManyBookmarksAFileHas() throws {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: directory) }
        let media = directory.appendingPathComponent("Episode.mkv")
        try Data().write(to: media)
        let file = directory.appendingPathComponent("History.json")
        let store = PlaybackHistoryStore(file: file)
        try store.recordOpened(media, position: 5, duration: 100)
        #expect(store.entries.first?.bookmarkCount == nil)
        try store.updateBookmarkCount(for: media, count: 3)
        try store.recordOpened(media, position: 9, duration: 100)
        let reopened = PlaybackHistoryStore(file: file)
        try reopened.load()
        #expect(reopened.entries.first?.bookmarkCount == 3)
        try reopened.updateBookmarkCount(for: media, count: 0)
        #expect(reopened.entries.first?.bookmarkCount == nil)
    }
}
