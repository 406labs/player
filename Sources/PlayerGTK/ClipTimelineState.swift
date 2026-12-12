import Foundation
import PlayerCore

/// The clip trim timeline's geometry and input rules, without GTK, mirroring the macOS clip range
/// canvas: a track inset 12 px on each side, handles picked within 10 px, a move strip along the
/// selection's top edge, and eight thumbnail tiles.
struct ClipTimelineState {
    /// The visible section, in seconds, and the drawing width in pixels.
    var viewport: ClosedRange<Double>
    var width: Double

    static let height = 82.0, inset = 12.0, trackTop = 22.0, trackHeight = 48.0
    static let handleSlop = 10.0, moveStrip = 5.0, frameCount = 8

    var trackWidth: Double { max(1, width - 2 * Self.inset) }
    private var span: Double { max(0.001, viewport.upperBound - viewport.lowerBound) }

    func x(_ time: Double) -> Double { Self.inset + (time - viewport.lowerBound) / span * trackWidth }
    /// The time under `x`, clamped to the visible section.
    func time(_ x: Double) -> Double {
        viewport.lowerBound + max(0, min(1, (x - Self.inset) / trackWidth)) * span
    }

    /// The times the thumbnails show: the middle of each of the eight tiles.
    var frameTimes: [Double] {
        (0..<Self.frameCount).map { viewport.lowerBound + (Double($0) + 0.5) / Double(Self.frameCount) * span }
    }

    enum Mode: Equatable { case start, end, move, scrub }

    /// What a press at (`x`, `y`) grabs: the nearer handle within reach (the start on a tie), the
    /// selection's top strip to move it, or the pictures to scrub.
    func hit(x: Double, y: Double, selection: ClipSelection) -> Mode {
        let startDistance = abs(x - self.x(selection.start)), endDistance = abs(x - self.x(selection.end))
        if min(startDistance, endDistance) <= Self.handleSlop { return startDistance <= endDistance ? .start : .end }
        if abs(y - Self.trackTop) <= Self.moveStrip && x >= self.x(selection.start) && x <= self.x(selection.end) { return .move }
        return .scrub
    }

    struct Drag {
        let mode: Mode
        let original: ClipSelection
        let originTime: Double
        let session: UUID
    }
    private(set) var drag: Drag?
    /// The handle the arrow keys move: the last one dragged, the start until then.
    private(set) var lastEdge = ClipSelection.Edge.start

    mutating func beginDrag(_ mode: Mode, at x: Double, selection: ClipSelection, session: UUID) {
        drag = Drag(mode: mode, original: selection, originTime: time(x), session: session)
        if mode == .end { lastEdge = .end } else if mode == .start || mode == .move { lastEdge = .start }
    }

    mutating func endDrag() { drag = nil }

    func dragIsValid(session: UUID) -> Bool { drag?.session == session }

    /// The selection a handle or move drag gives at `x`, and the time the video should show:
    /// the start, or the last frame before the end. Scrubbing changes no selection.
    func dragged(to x: Double, step: Double) -> (selection: ClipSelection, preview: Double)? {
        guard let drag else { return nil }
        var next = drag.original
        switch drag.mode {
        case .start: next.set(.start, to: time(x), step: step)
        case .end: next.set(.end, to: time(x), step: step)
        case .move: next.move(by: time(x) - drag.originTime)
        case .scrub: return nil
        }
        return (next, drag.mode == .end ? Self.endPreview(next, step: step) : next.start)
    }

    /// Left or right on the last-dragged handle: one frame, or one second when `coarse`.
    func nudged(_ selection: ClipSelection, later: Bool, coarse: Bool, step: Double) -> (selection: ClipSelection, preview: Double)? {
        var next = selection
        let delta = (coarse ? 1 : step) * (later ? 1 : -1)
        next.set(lastEdge, to: (lastEdge == .start ? next.start : next.end) + delta, step: step)
        return (next, lastEdge == .start ? next.start : Self.endPreview(next, step: step))
    }

    private static func endPreview(_ selection: ClipSelection, step: Double) -> Double {
        max(selection.start, selection.end - step)
    }

    enum Scroll: Equatable {
        case pan(seconds: Double)
        case zoom(delta: Double, anchor: Double)
    }

    /// A wheel step pans a tenth of the view; with Ctrl it zooms around the pointer, as the visual
    /// subtitle timeline does.
    func scroll(dx: Double, dy: Double, zoom: Bool, pointerX: Double) -> Scroll {
        let delta = abs(dx) > abs(dy) ? dx : dy
        if zoom { return .zoom(delta: -delta * 10, anchor: (pointerX - Self.inset) / trackWidth) }
        return .pan(seconds: delta * 0.1 * span)
    }
}
