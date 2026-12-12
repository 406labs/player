import Testing
import PlayerCore
@testable import PlayerGTK

struct TimelineBookmarksTests {
    private let track = TimelineTrack(start: 0, length: 1_000, duration: 100)

    @Test func pointerPositionsMapToTimesClampedToTheTimeline() {
        #expect(track.time(at: 500) == 50)
        #expect(track.time(at: -20) == 0)
        #expect(track.time(at: 1_200) == 100)
        #expect(TimelineTrack(start: 12, length: 1_000, duration: 100).time(at: 512) == 50)
    }

    @Test func aMarkerCountsAsNearWithinFivePixels() {
        let bookmarks = [Bookmark(time: 50)]
        #expect(track.bookmark(near: 504, in: bookmarks) == Bookmark(time: 50))
        #expect(track.bookmark(near: 506, in: bookmarks) == nil)
    }

    @Test func theCloserOfTwoNearMarkersWins() {
        let bookmarks = [Bookmark(time: 50), Bookmark(time: 50.6, label: "Later")]
        #expect(track.bookmark(near: 504, in: bookmarks) == Bookmark(time: 50.6, label: "Later"))
        #expect(track.bookmark(near: 502, in: bookmarks) == Bookmark(time: 50))
    }

    @Test func anUnknownDurationHasNoMarkers() {
        let empty = TimelineTrack(start: 0, length: 1_000, duration: 0)
        #expect(empty.bookmark(near: 0, in: [Bookmark(time: 0)]) == nil)
        #expect(empty.time(at: 500) == 0)
    }
}
