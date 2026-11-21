import Testing
@testable import PlayerCore

struct ClipSelectionTests {
    @Test func readableTimesRoundTripWithoutOvershootingEnd() {
        #expect(ClipSelection.timestamp(1714.796) == "28:34.796")
        #expect(ClipSelection.timestamp(3700.125) == "01:01:40.125")
        for time in [0.0, 59.9998, 1714.796, 3700.125, 7180.999] {
            let parsed = PlaybackNavigation.time(ClipSelection.timestamp(time))!
            #expect(parsed <= time + 0.000001)
            #expect(abs(time - parsed) < 0.001)
        }
    }
    @Test func handlesStayOrderedAndWithinMedia() throws {
        var selection = try #require(ClipSelection(start: 20, end: 30, duration: 100))
        selection.set(.start, to: 80, step: 0.04)
        #expect(abs(selection.start - 29.96) < 0.00001)
        selection.set(.end, to: -10, step: 0.04)
        #expect(selection.end > selection.start)
        selection.set(.start, to: -100, step: 0.04)
        #expect(selection.start == 0)
        selection.set(.end, to: 500, step: 0.04)
        #expect(selection.end == 100)
    }
    @Test func movingSelectionPreservesLengthAtBothEdges() throws {
        var selection = try #require(ClipSelection(start: 20, end: 30, duration: 100))
        selection.move(by: 90)
        #expect(selection.start == 90 && selection.end == 100)
        selection.move(by: -500)
        #expect(selection.start == 0 && selection.end == 10)
    }
    @Test func zoomAndPanRemainInsideTheFile() throws {
        let selection = try #require(ClipSelection(start: 1714, end: 1744, duration: 2500))
        let fitted = selection.viewport()
        #expect(fitted.contains(selection.start) && fitted.contains(selection.end))
        #expect(fitted.upperBound - fitted.lowerBound < 60)
        #expect(selection.viewport(span: 5000) == 0...2500)
        #expect(selection.viewport(span: 10, center: 0) == 0...10)
        #expect(selection.viewport(span: 10, center: 2500) == 2490...2500)
    }
    @Test func rejectsInvalidRangesAndIgnoresNonfiniteDrags() throws {
        #expect(ClipSelection(start: 0, end: 0, duration: 10) == nil)
        #expect(ClipSelection(start: 1, end: 20, duration: 10) == nil)
        #expect(ClipSelection(start: .nan, end: 5, duration: 10) == nil)
        var selection = try #require(ClipSelection(start: 1, end: 5, duration: 10))
        let original = selection
        selection.move(by: .infinity); selection.set(.end, to: .nan, step: 0.04)
        #expect(selection == original)
    }
}
