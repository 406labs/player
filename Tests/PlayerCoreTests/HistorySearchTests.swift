import Foundation
import Testing
@testable import PlayerCore

struct HistorySearchTests {
    private func entry(_ path: String) -> PlaybackHistoryEntry {
        PlaybackHistoryEntry(id: UUID(), url: URL(fileURLWithPath: path), lastPlayed: Date(), position: 10, duration: 100)
    }

    @Test func searchesFilenameAndFolderWithTheSameRulesAsSubtitles() {
        let episode = entry("/missing/Suíts S03/Episode-02.mkv")
        let other = entry("/missing/Suits S04/Episode-02.mkv")
        let entries = [episode, other]
        #expect(PlaybackHistoryEntry.search(entries, query: "02 SUITS! s03").map(\.id) == [episode.id])
        #expect(PlaybackHistoryEntry.search(entries, query: "s03 02 suits").map(\.id) == [episode.id])
        #expect(PlaybackHistoryEntry.search(entries, query: "epis sui").map(\.id) == entries.map(\.id))
        #expect(PlaybackHistoryEntry.search(entries, query: "suits missingword").isEmpty)
        #expect(PlaybackHistoryEntry.search(entries, query: "suits mkv").isEmpty)
    }

    @Test func matchesVisibleTitlesRatherThanHiddenFileExtensions() {
        let episode = entry("/Movies/Suits S03/Suits S03E01.avi")
        let video = entry("/Designer/renders/vid1_0001-0096.mkv")
        #expect(PlaybackHistoryEntry.search([episode, video], query: "vi").map(\.id) == [video.id])
        #expect(PlaybackHistoryEntry.search([episode, video], query: "suits").map(\.id) == [episode.id])
    }

    @Test func clearingOrTypingOnlyPunctuationRestoresEveryEntryInOrder() {
        let entries = [entry("/Movies/One.mp4"), entry("/Movies/Two.mkv")]
        for query in ["", " \n\t ", "?! — 😊"] {
            #expect(PlaybackHistoryEntry.search(entries, query: query) == entries)
        }
    }
}
