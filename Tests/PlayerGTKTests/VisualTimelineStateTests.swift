import Foundation
import Testing
import PlayerCore
@testable import PlayerGTK

struct VisualTimelineStateTests {
    private let session = UUID()
    private let cues = (0..<50).map { SubtitleCue(id: $0 + 1, start: Double($0) * 10, end: Double($0) * 10 + 2, text: "Line \($0 + 1)") }

    /// A 30 s view 600 px wide: 20 px per second.
    private func state(start: Double = 0) -> VisualTimelineState {
        var state = VisualTimelineState(); state.start = start; state.span = 30; state.width = 600
        return state
    }

    @Test func timeAndPixelsRoundTrip() {
        let view = state(start: 100)
        #expect(view.x(115) == 300)
        #expect(view.time(300) == 115)
        #expect(abs(view.time(view.x(123.45)) - 123.45) < 1e-9)
    }

    @Test func blocksSitInLanesAndCanBeHit() {
        let overlapping = [SubtitleCue(id: 1, start: 1, end: 4, text: "a"), SubtitleCue(id: 2, start: 2, end: 5, text: "b"),
                           SubtitleCue(id: 3, start: 10, end: 11, text: "c")]
        let blocks = state().blocks(overlapping, sync: SubtitleSync())
        #expect(blocks.map(\.y) == [92, 115, 92])
        #expect(blocks.first { $0.contains(50, 100) }?.cue.id == 1)
        #expect(blocks.first { $0.contains(50, 120) }?.cue.id == 2)
        #expect(blocks.first { $0.contains(210, 95) }?.cue.id == 3)
        #expect(blocks.first { $0.contains(500, 95) } == nil)
    }

    /// Dragging a block 1.5 s to the right moves every line.
    @Test func wholeTrackDragShiftsTheOffset() {
        var view = state()
        view.beginDrag(at: 40, cue: cues[0], sync: SubtitleSync(), session: session, track: 1, following: false)
        view.moveDrag(to: 70, targets: [], snapping: true, bypass: false)
        let applied = view.endDrag(session: session, track: 1, sync: SubtitleSync())
        #expect(abs((applied?.offset ?? 0) - 1.5) < 1e-9)
        #expect(applied?.shifts.isEmpty == true)
        #expect(view.drag == nil)
    }

    /// Ctrl-dragging line 40 by −2 s moves it and later lines; earlier ones keep their timing.
    @Test func ctrlDragShiftsThisLineAndLater() throws {
        var view = state(start: 380)
        let line40 = cues[39]
        view.beginDrag(at: 400, cue: line40, sync: SubtitleSync(), session: session, track: 1, following: true)
        #expect(view.dragCaption()?.hasPrefix("This line + later") == true)
        view.moveDrag(to: 360, targets: [], snapping: false, bypass: false)
        let ended = view.endDrag(session: session, track: 1, sync: SubtitleSync())
        let applied = try #require(ended)
        #expect(applied.offset == 0)
        #expect(abs(applied.shift(at: line40.start) + 2) < 1e-9)
        #expect(abs(applied.shift(at: cues[45].start) + 2) < 1e-9)
        #expect(applied.shift(at: cues[38].start) == 0)
    }

    /// Releasing near a sound onset snaps the line's start to it; holding Shift lets it move freely.
    @Test func snappingFollowsOnsetsUnlessBypassed() {
        var view = state()
        // Line 2 starts at 10 s; dropping it 1.2 s later lands 0.1 s from an onset at 11.3 s.
        view.beginDrag(at: 200, cue: cues[1], sync: SubtitleSync(), session: session, track: 1, following: false)
        view.moveDrag(to: 224, targets: [11.3], snapping: true, bypass: false)
        #expect(view.drag?.snap == 11.3)
        #expect(abs((view.drag?.offset ?? 0) - 1.3) < 1e-9)
        view.moveDrag(to: 224, targets: [11.3], snapping: true, bypass: true)
        #expect(view.drag?.snap == nil)
        #expect(abs((view.drag?.offset ?? 0) - 1.2) < 1e-9)
    }

    @Test func smallMovesAndStaleDragsApplyNothing() {
        var view = state()
        view.beginDrag(at: 40, cue: cues[0], sync: SubtitleSync(), session: session, track: 1, following: false)
        view.moveDrag(to: 42, targets: [], snapping: true, bypass: false)
        #expect(view.endDrag(session: session, track: 1, sync: SubtitleSync()) == nil)

        view.beginDrag(at: 40, cue: cues[0], sync: SubtitleSync(), session: session, track: 1, following: false)
        view.moveDrag(to: 100, targets: [], snapping: true, bypass: false)
        #expect(view.endDrag(session: session, track: 2, sync: SubtitleSync()) == nil)

        view.beginDrag(at: 40, cue: cues[0], sync: SubtitleSync(), session: session, track: 1, following: false)
        view.moveDrag(to: 100, targets: [], snapping: true, bypass: false)
        #expect(view.endDrag(session: UUID(), track: 1, sync: SubtitleSync()) == nil)

        view.beginDrag(at: 40, cue: cues[0], sync: SubtitleSync(), session: session, track: 1, following: false)
        view.moveDrag(to: 100, targets: [], snapping: true, bypass: false)
        var changed = SubtitleSync()
        changed.offset = 0.5
        #expect(view.endDrag(session: session, track: 1, sync: changed) == nil)
    }

    @Test func arrowsNudgeByATenthOrAHundredth() {
        let cue = cues[10]
        #expect(VisualTimelineState.nudged(SubtitleSync(), cue: cue, later: false, fine: false, followingOnly: false).offset == -0.1)
        #expect(VisualTimelineState.nudged(SubtitleSync(), cue: cue, later: true, fine: true, followingOnly: false).offset == 0.01)
        let limited = VisualTimelineState.nudged(SubtitleSync(), cue: cue, later: true, fine: false, followingOnly: true)
        #expect(limited.offset == 0)
        #expect(abs(limited.shift(at: cue.start) - 0.1) < 1e-9)
        #expect(limited.shift(at: cues[9].start) == 0)
    }

    @Test func scrollPansAndCtrlScrollZoomsAroundThePointer() {
        var view = state(start: 100)
        view.scroll(dx: 0, dy: 1, zoom: false, pointerX: 0, duration: 1_000)
        #expect(view.start == 103)
        let anchor = view.time(150)
        view.scroll(dx: 0, dy: -1, zoom: true, pointerX: 150, duration: 1_000)
        #expect(view.span < 30)
        #expect(abs(view.time(150) - anchor) < 1e-6)
    }
}
