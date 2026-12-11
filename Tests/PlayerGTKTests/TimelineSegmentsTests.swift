import Testing
import PlayerCore
@testable import PlayerGTK

struct TimelineSegmentsTests {
    private let track = TimelineTrack(start: 0, length: 300, duration: 1_500)

    @Test func aSegmentSpansItsTimesOnTheTrack() {
        let intro = IntroInterval(start: 60, end: 150)
        #expect(SegmentMarks.spans([intro], on: track) == [TimelineSpan(start: 12, end: 30)])
        let shifted = TimelineTrack(start: 7, length: 300, duration: 1_500)
        #expect(SegmentMarks.spans([intro], on: shifted) == [TimelineSpan(start: 19, end: 37)])
    }

    @Test func overlappingSegmentsMergeIntoOneSpan() {
        let intro = IntroInterval(start: 60, end: 150), outro = IntroInterval(start: 140, end: 200)
        #expect(SegmentMarks.spans([outro, intro], on: track) == [TimelineSpan(start: 12, end: 40)])
        let apart = IntroInterval(start: 1_400, end: 1_500)
        #expect(SegmentMarks.spans([intro, apart], on: track)
            == [TimelineSpan(start: 12, end: 30), TimelineSpan(start: 280, end: 300)])
    }

    @Test func aDismissedSegmentHasNoSpan() {
        let outro = IntroInterval(start: 1_400, end: 1_500)
        #expect(SegmentMarks.spans([nil, outro], on: track) == [TimelineSpan(start: 280, end: 300)])
        #expect(SegmentMarks.spans([nil, nil], on: track).isEmpty)
    }

    @Test func anUnknownDurationHasNoSpans() {
        let unknown = TimelineTrack(start: 0, length: 300, duration: 0)
        #expect(SegmentMarks.spans([IntroInterval(start: 60, end: 150)], on: unknown).isEmpty)
        // A segment past the end of the file is not drawn either.
        #expect(SegmentMarks.spans([IntroInterval(start: 1_400, end: 1_600)], on: track).isEmpty)
    }

    @Test func dashesFollowTheMacLengths() {
        let dashes = SegmentMarks.dashes(along: [TimelineSpan(start: 12, end: 30)], leaving: nil)
        #expect(Array(dashes.prefix(3)) == [TimelineSpan(start: 12, end: 17), TimelineSpan(start: 20, end: 25),
                                             TimelineSpan(start: 28, end: 30)])
        #expect(dashes.count == 3)
    }

    @Test func aSegmentShorterThanOneDashStillGetsADash() {
        let short = SegmentMarks.dashes(along: [TimelineSpan(start: 50, end: 52)], leaving: nil)
        #expect(short.first?.start == 50)
        #expect(!short.isEmpty)
        // Under a pixel wide, the span still shows a one-pixel dash.
        let tiny = SegmentMarks.spans([IntroInterval(start: 60, end: 61)], on: track)
        #expect(SegmentMarks.dashes(along: tiny, leaving: nil) == [TimelineSpan(start: 12, end: 13)])
    }

    @Test func dashesLeaveTheKnobUncovered() {
        let knob = TimelineSpan(start: 40, end: 60)
        let dashes = SegmentMarks.dashes(along: [TimelineSpan(start: 0, end: 100)], leaving: knob)
        #expect(!dashes.contains { $0.start < knob.end && $0.end > knob.start })
        // The dash that runs under the knob's right edge is cut at the edge, and the ones before it stay.
        #expect(dashes.contains(TimelineSpan(start: 32, end: 37)))
        #expect(dashes.contains(TimelineSpan(start: 60, end: 61)))
        #expect(dashes.last == TimelineSpan(start: 96, end: 100))
    }

    @Test func onlyAKnobOverASpanNeedsARedraw() {
        let spans = [TimelineSpan(start: 12, end: 30)]
        #expect(SegmentMarks.knob(TimelineSpan(start: 25, end: 35), touches: spans))
        #expect(!SegmentMarks.knob(TimelineSpan(start: 31, end: 41), touches: spans))
        #expect(!SegmentMarks.knob(TimelineSpan(start: 25, end: 35), touches: []))
    }
}
