import Foundation
import PlayerCore

/// The visual subtitle timeline's geometry, dragging, snapping and nudging rules, without GTK,
/// mirroring the macOS timeline canvas so both platforms shift subtitles the same way.
struct VisualTimelineState {
    /// The visible section, in video seconds, and the drawing width in pixels.
    var start = 0.0, span = 30.0, width = 1.0
    /// Heights of the drawing: the scrub strip above `blockTop`, then three lanes of blocks.
    static let height = 174.0, scrubHeight = 90.0, blockTop = 92.0, laneStep = 23.0, blockHeight = 21.0

    func x(_ time: Double) -> Double { (time - start) / span * width }
    func time(_ x: Double) -> Double { start + x / max(1, width) * span }

    struct Block: Equatable {
        let cue: SubtitleCue
        let x: Double, y: Double, width: Double
        func contains(_ px: Double, _ py: Double) -> Bool {
            px >= x && px <= x + width && py >= y && py <= y + VisualTimelineState.blockHeight
        }
    }

    /// The visible cues as blocks, laid out in up to three lanes so overlapping lines stay apart.
    func blocks(_ cues: [SubtitleCue], sync: SubtitleSync) -> [Block] {
        var laneEnds = [Double](repeating: -.infinity, count: 3)
        return cues.compactMap { cue in
            let a = sync.videoTime(for: cue.start), b = sync.videoTime(for: cue.end, cueStart: cue.start)
            guard b >= start, a <= start + span else { return nil }
            let lane = laneEnds.firstIndex(where: { $0 <= a }) ?? 2
            laneEnds[lane] = b
            return Block(cue: cue, x: x(a), y: Self.blockTop + Double(lane) * Self.laneStep, width: max(3, x(b) - x(a)))
        }
    }

    // MARK: - Dragging a block

    struct Drag {
        let pointX: Double
        let cue: SubtitleCue
        let original: SubtitleSync
        let session: UUID
        let track: Int
        /// Ctrl was held when the drag began: only this line and later ones move.
        let following: Bool
        var offset: Double
        var snap: Double?
        var moved = false
    }
    var drag: Drag?

    mutating func beginDrag(at pointX: Double, cue: SubtitleCue, sync: SubtitleSync, session: UUID, track: Int, following: Bool) {
        drag = Drag(pointX: pointX, cue: cue, original: sync, session: session, track: track, following: following,
                    offset: sync.offset + sync.shift(at: cue.start))
    }

    /// Moves the dragged block to `pointX`, snapping its start or end to the cursor or a sound onset
    /// within 8 pixels unless snapping is off or bypassed (Shift on Linux).
    mutating func moveDrag(to pointX: Double, targets: [Double], snapping: Bool, bypass: Bool) {
        guard var drag else { return }
        let delta = pointX - drag.pointX
        guard abs(delta) >= 3 || drag.moved else { return }
        drag.moved = true
        let proposed = drag.original.offset + drag.original.shift(at: drag.cue.start) + delta / max(1, width) * span
        let snap = VisualSubtitleTiming.snappedOffset(proposed: proposed, cue: drag.cue, rate: drag.original.rate,
            targets: targets, tolerance: snapping && !bypass ? 8 / max(1, width) * span : 0)
        drag.offset = snap.offset; drag.snap = snap.target
        self.drag = drag
    }

    /// The timing the drag would apply, or `sync` when nothing is being dragged.
    func displayedSync(_ sync: SubtitleSync) -> SubtitleSync {
        guard let drag else { return sync }
        var value = drag.original
        let delta = drag.offset - (value.offset + value.shift(at: drag.cue.start))
        if drag.following { value.shiftFollowing(from: drag.cue.start, by: delta) } else { value.offset += delta }
        return value
    }

    /// Whether `cue` moves with the current drag, for highlighting.
    func isAffected(_ cue: SubtitleCue) -> Bool {
        drag.map { $0.moved && (!$0.following || cue.start >= $0.cue.start) } ?? false
    }

    /// Whether the drag still applies to what is playing: same file, same track, timing unchanged underneath.
    func dragIsValid(session: UUID, track: Int, sync: SubtitleSync) -> Bool {
        guard let drag else { return false }
        return drag.session == session && drag.track == track && drag.original == sync
    }

    /// Ends the drag and returns the timing to apply, if the block moved and the drag is still valid.
    mutating func endDrag(session: UUID, track: Int, sync: SubtitleSync) -> SubtitleSync? {
        defer { drag = nil }
        guard let drag, drag.moved, dragIsValid(session: session, track: track, sync: sync) else { return nil }
        return displayedSync(sync)
    }

    /// The scope and amount shown while dragging.
    func dragCaption() -> String? {
        guard let drag else { return nil }
        let suffix = drag.snap == nil ? "Release to apply · Esc to cancel" : "Snapped · Release to apply"
        let delta = drag.offset - drag.original.offset - drag.original.shift(at: drag.cue.start)
        return String(format: "%@ · %+.2f s · %@", drag.following ? "This line + later" : "All lines", delta, suffix)
    }

    // MARK: - Keyboard

    /// Left/Right nudge the timing by 0.1 s, or 0.01 s with Shift; Ctrl limits it to `cue` and later lines.
    static func nudged(_ sync: SubtitleSync, cue: SubtitleCue, later: Bool, fine: Bool, followingOnly: Bool) -> SubtitleSync {
        var value = sync
        let delta = (later ? 1.0 : -1.0) * (fine ? 0.01 : 0.1)
        if followingOnly { value.shiftFollowing(from: cue.start, by: delta) } else { value.offset += delta }
        return value
    }

    // MARK: - Moving the view

    mutating func center(on time: Double, duration: Double) {
        start = VisualSubtitleTiming.rangeStart(center: time, span: span, duration: duration)
    }

    mutating func pan(by seconds: Double, duration: Double) {
        center(on: start + span / 2 + seconds, duration: duration)
    }

    /// Ctrl+scroll zooms around the pointer; plain scroll pans. Deltas follow GTK's scroll units.
    mutating func scroll(dx: Double, dy: Double, zoom: Bool, pointerX: Double, duration: Double) {
        let delta = abs(dx) > abs(dy) ? dx : dy
        if zoom {
            let range = VisualSubtitleTiming.zoomedRange(start: start, span: span, delta: -delta * 10,
                                                         anchor: pointerX / max(1, width), duration: duration)
            start = range.start; span = range.span
        } else {
            pan(by: delta * 0.1 * span, duration: duration)
        }
    }
}
