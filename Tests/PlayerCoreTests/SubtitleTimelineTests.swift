import Testing
@testable import PlayerCore

struct SubtitleTimelineTests {
    let cues = [SubtitleCue(id: 0, start: 2, end: 5, text: "First"),
                SubtitleCue(id: 1, start: 4, end: 6, text: "Overlapping"),
                SubtitleCue(id: 2, start: 8, end: 10, text: "Later")]

    @Test func retainsLatestCueUntilNextStartIncludingGapsAndOverlaps() {
        #expect(Subtitles.activeCueIDs(cues, at: 1, sync: .init()).isEmpty)
        #expect(Subtitles.activeCueIDs(cues, at: 2, sync: .init()) == [0])
        #expect(Subtitles.activeCueIDs(cues, at: 4, sync: .init()) == [1])
        #expect(Subtitles.activeCueIDs(cues, at: 5, sync: .init()) == [1])
        #expect(Subtitles.activeCueIDs(cues, at: 7, sync: .init()) == [1])
        #expect(Subtitles.activeCueIDs(cues, at: 10, sync: .init()) == [2])
    }

    @Test func holdsFirstLineFromTwoToTenSeconds() {
        let cues = [SubtitleCue(id: 0, start: 2, end: 4, text: "First"),
                    SubtitleCue(id: 1, start: 10, end: 13, text: "Second")]
        for time in [2.0, 4, 7, 9.999] { #expect(Subtitles.activeCueIDs(cues, at: time, sync: .init()) == [0]) }
        #expect(Subtitles.activeCueIDs(cues, at: 10, sync: .init()) == [1])
        #expect(Subtitles.activeCueIDs(cues, at: 20, sync: .init()) == [1])
    }

    @Test func usesSavedOffsetAndDriftForForwardAndBackwardSeeks() {
        let sync = SubtitleSync(offset: -1, rate: 2)
        #expect(Subtitles.activeCueIDs(cues, at: 15, sync: sync) == [2])
        #expect(Subtitles.activeCueIDs(cues, at: 3, sync: sync) == [0])
        #expect(Subtitles.activeCueIDs(cues, at: 11, sync: sync) == [1])
        #expect(Subtitles.activeCueIDs(cues, at: .nan, sync: sync).isEmpty)
    }
}
