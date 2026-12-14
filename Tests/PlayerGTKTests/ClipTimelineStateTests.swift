import Foundation
import Testing
import PlayerCore
@testable import PlayerGTK

struct ClipTimelineStateTests {
    private let session = UUID()

    /// A 624 px wide view over 0–60 s, so the 600 px track maps ten pixels to each second.
    private func state(viewport: ClosedRange<Double> = 0...60) -> ClipTimelineState {
        ClipTimelineState(viewport: viewport, width: 624)
    }

    private func selection(_ start: Double, _ end: Double) -> ClipSelection {
        ClipSelection(start: start, end: end, duration: 120)!
    }

    @Test func timeAndPixelsRoundTrip() {
        let view = state(viewport: 30...90)
        #expect(view.x(30) == 12)
        #expect(view.x(90) == 612)
        #expect(view.time(312) == 60)
        #expect(abs(view.time(view.x(47.25)) - 47.25) < 1e-9)
        #expect(view.time(-50) == 30)
        #expect(view.time(9_000) == 90)
    }

    @Test func pressesPickHandlesTheMoveStripOrScrubbing() {
        let view = state(), clip = selection(10, 20)
        #expect(view.hit(x: 119, y: 50, selection: clip) == .start)
        #expect(view.hit(x: 217, y: 50, selection: clip) == .end)
        #expect(view.hit(x: 160, y: 22, selection: clip) == .move)
        #expect(view.hit(x: 160, y: 50, selection: clip) == .scrub)
        #expect(view.hit(x: 400, y: 22, selection: clip) == .scrub)
        let short = selection(10, 10.5)
        #expect(view.hit(x: 114.5, y: 50, selection: short) == .start)
        #expect(view.hit(x: 116, y: 50, selection: short) == .end)
    }

    @Test func handleDragsKeepTheSelectionOrderedAndPreviewTheMovedEdge() {
        var view = state()
        view.beginDrag(.end, at: 212, selection: selection(10, 20), session: session)
        let longer = view.dragged(to: 312, step: 0.04)
        #expect(abs((longer?.selection.end ?? 0) - 30) < 1e-9)
        #expect(abs((longer?.preview ?? 0) - 29.96) < 1e-9)

        view.beginDrag(.start, at: 112, selection: selection(10, 20), session: session)
        let crossed = view.dragged(to: 400, step: 0.04)
        #expect(crossed?.selection.start ?? 0 < crossed?.selection.end ?? 0)
        #expect(abs((crossed?.selection.length ?? 0) - 0.04) < 1e-9)
        #expect(crossed?.preview == crossed?.selection.start)
    }

    @Test func movingKeepsTheLengthInsideTheFile() {
        var view = state(viewport: 60...120)
        view.beginDrag(.move, at: 112, selection: selection(70, 80), session: session)
        let moved = view.dragged(to: 1_000, step: 0.04)
        #expect(abs((moved?.selection.end ?? 0) - 120) < 1e-9)
        #expect(abs((moved?.selection.length ?? 0) - 10) < 1e-9)
        #expect(abs((moved?.preview ?? 0) - 110) < 1e-9)
    }

    @Test func scrubbingReportsNoSelection() {
        var view = state()
        view.beginDrag(.scrub, at: 112, selection: selection(10, 20), session: session)
        #expect(view.dragged(to: 312, step: 0.04) == nil)
        #expect(view.time(312) == 30)
    }

    @Test func arrowsMoveTheLastDraggedHandle() {
        var view = state()
        let clip = selection(10, 20)
        let early = view.nudged(clip, later: false, coarse: false, step: 0.04)
        #expect(abs((early?.selection.start ?? 0) - 9.96) < 1e-9)
        #expect(abs((early?.selection.end ?? 0) - 20) < 1e-9)

        view.beginDrag(.end, at: 212, selection: clip, session: session)
        view.endDrag()
        let later = view.nudged(clip, later: true, coarse: true, step: 0.04)
        #expect(abs((later?.selection.end ?? 0) - 21) < 1e-9)
        #expect(abs((later?.preview ?? 0) - 20.96) < 1e-9)
    }

    @Test func aScrubOrMoveSendsTheArrowsBackToTheStart() {
        var view = state()
        let clip = selection(10, 20)
        view.beginDrag(.end, at: 212, selection: clip, session: session)
        view.endDrag()
        view.beginDrag(.scrub, at: 400, selection: clip, session: session)
        view.endDrag()
        let nudged = view.nudged(clip, later: true, coarse: true, step: 0.04)
        #expect(abs((nudged?.selection.start ?? 0) - 11) < 1e-9)
        #expect(abs((nudged?.selection.end ?? 0) - 20) < 1e-9)
    }

    @Test func scrollingPansOrZoomsAroundThePointer() {
        let view = state()
        #expect(panned(view.scroll(dx: 0, dy: 3, zoom: false, pointerX: 312), by: 18))
        #expect(panned(view.scroll(dx: -2, dy: 1, zoom: false, pointerX: 312), by: -12))
        #expect(view.scroll(dx: 0, dy: -1, zoom: true, pointerX: 162) == .zoom(delta: 10, anchor: 0.25))
    }

    private func panned(_ scroll: ClipTimelineState.Scroll, by seconds: Double) -> Bool {
        if case .pan(let value) = scroll { return abs(value - seconds) < 1e-9 }
        return false
    }

    @Test func framesSampleTheMiddleOfEachTile() {
        let times = state(viewport: 0...16).frameTimes
        #expect(times.count == 8)
        #expect(times.first == 1)
        #expect(times.last == 15)
    }

    @Test func aDragFromAnotherFileIsDropped() {
        var view = state()
        view.beginDrag(.end, at: 212, selection: selection(10, 20), session: session)
        #expect(view.dragIsValid(session: session))
        #expect(!view.dragIsValid(session: UUID()))
        view.endDrag()
        #expect(!view.dragIsValid(session: session))
    }
}
