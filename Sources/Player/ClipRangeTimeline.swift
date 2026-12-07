import AppKit
import SwiftUI
import PlayerCore
import PlayerPresentation

struct ClipRangeTimeline: NSViewRepresentable {
    @Bindable var model: PlayerModel
    @Bindable var exporter: ClipExportController
    func makeNSView(context: Context) -> ClipRangeCanvas { ClipRangeCanvas() }
    func updateNSView(_ view: ClipRangeCanvas, context: Context) {
        view.enabled = context.environment.isEnabled && exporter.source?.media == model.media
        if !view.tracking { view.selection = exporter.selection }
        view.viewport = exporter.viewport; view.position = model.position; view.step = model.clipFrameStep
        view.accent = NSColor(PlayerPreferences.shared.accentColor)
        view.onTracking = { editing in
            if editing { model.stopClipPreview(); model.mpv.set("pause", "yes"); model.paused = true }
            model.setScrubbing(editing)
        }
        view.onSelection = { selection, preview in exporter.setSelection(selection); model.scrub(to: preview) }
        view.onScrub = { model.scrub(to: $0) }
        view.onPan = { exporter.pan(by: $0) }
        view.onZoom = { exporter.zoom(delta: $0, anchor: $1) }
        if view.enabled { view.loadFrames(media: exporter.source?.videoStream == nil ? nil : exporter.source?.media) }
        else { view.stop() }
        view.window?.invalidateCursorRects(for: view)
        view.needsDisplay = true
    }
    static func dismantleNSView(_ view: ClipRangeCanvas, coordinator: ()) { view.stop() }
}

final class ClipRangeCanvas: NSView {
    var selection: ClipSelection?
    var viewport: ClosedRange<Double> = 0...1
    var position = 0.0
    var step = 1.0 / 30
    var accent = NSColor.systemBlue
    var enabled = true
    private(set) var tracking = false
    var onTracking: ((Bool) -> Void)?
    var onSelection: ((ClipSelection, Double) -> Void)?
    var onScrub: ((Double) -> Void)?
    var onPan: ((Double) -> Void)?
    var onZoom: ((Double, Double) -> Void)?
    private enum Drag { case start, end, move, scrub }
    private var drag: Drag = .scrub
    private var original: ClipSelection?
    private var originTime = 0.0
    private var frames: [NSImage?] = Array(repeating: nil, count: 8)
    private var frameKey = ""
    private var generation = UUID()
    private let provider = TimelinePreviewProvider()
    private var pendingFrames: DispatchWorkItem?
    var loadedFrameCount: Int { frames.compactMap { $0 }.count }
    override var isFlipped: Bool { true }
    override var acceptsFirstResponder: Bool { true }
    var trackRect: NSRect { NSRect(x: 12, y: 22, width: max(1, bounds.width - 24), height: 48) }
    func x(for time: Double) -> Double { trackRect.minX + (time - viewport.lowerBound) / max(0.001, viewport.upperBound - viewport.lowerBound) * trackRect.width }
    func time(at x: Double) -> Double {
        viewport.lowerBound + max(0, min(1, (x - trackRect.minX) / trackRect.width)) * (viewport.upperBound - viewport.lowerBound)
    }
    override init(frame frameRect: NSRect) {
        super.init(frame: frameRect)
        setAccessibilityElement(true); setAccessibilityRole(.group)
        setAccessibilityLabel("Clip range timeline")
        setAccessibilityHelp("Drag the start or end handle to trim. Drag the top of the selection to move it. Click the pictures to seek. Arrow keys adjust the last handle; Shift adjusts one second.")
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }
    override func draw(_ dirtyRect: NSRect) {
        let rect = trackRect
        NSColor.black.withAlphaComponent(0.35).setFill(); NSBezierPath(roundedRect: rect, xRadius: 4, yRadius: 4).fill()
        NSGraphicsContext.saveGraphicsState()
        NSBezierPath(roundedRect: rect, xRadius: 4, yRadius: 4).addClip()
        for (index, image) in frames.enumerated() {
            let tile = NSRect(x: rect.minX + Double(index) * rect.width / 8, y: rect.minY, width: rect.width / 8, height: rect.height)
            if let image, image.size.width > 0, image.size.height > 0 {
                let scale = max(tile.width / image.size.width, tile.height / image.size.height)
                let crop = NSRect(x: (image.size.width - tile.width / scale) / 2, y: (image.size.height - tile.height / scale) / 2,
                                  width: tile.width / scale, height: tile.height / scale)
                image.draw(in: tile, from: crop, operation: .sourceOver, fraction: 0.8, respectFlipped: true, hints: nil)
            }
        }
        if let selection {
            let left = max(rect.minX, min(rect.maxX, x(for: selection.start)))
            let right = max(rect.minX, min(rect.maxX, x(for: selection.end)))
            NSColor.black.withAlphaComponent(0.65).setFill()
            NSRect(x: rect.minX, y: rect.minY, width: left - rect.minX, height: rect.height).fill()
            NSRect(x: right, y: rect.minY, width: rect.maxX - right, height: rect.height).fill()
        }
        NSGraphicsContext.restoreGraphicsState()
        let text: [NSAttributedString.Key: Any] = [.font: NSFont.monospacedDigitSystemFont(ofSize: 10, weight: .regular), .foregroundColor: NSColor.secondaryLabelColor]
        for index in 0...4 {
            let value = viewport.lowerBound + Double(index) / 4 * (viewport.upperBound - viewport.lowerBound)
            let label = NSAttributedString(string: clockTime(value), attributes: text)
            label.draw(at: NSPoint(x: min(bounds.width - label.size().width, max(0, x(for: value) - label.size().width / 2)), y: 1))
        }
        if let selection {
            let left = max(rect.minX, min(rect.maxX, x(for: selection.start))), right = max(rect.minX, min(rect.maxX, x(for: selection.end)))
            accent.setStroke()
            let border = NSBezierPath(rect: NSRect(x: left, y: rect.minY - 2, width: right - left, height: rect.height + 4))
            border.lineWidth = 2; border.stroke()
            accent.setFill(); NSRect(x: left, y: rect.minY - 4, width: right - left, height: 5).fill()
            for time in [selection.start, selection.end] where viewport.contains(time) {
                let handle = NSRect(x: x(for: time) - 6, y: rect.minY - 4, width: 12, height: rect.height + 8)
                accent.setFill(); NSBezierPath(roundedRect: handle, xRadius: 3, yRadius: 3).fill()
                NSColor.black.withAlphaComponent(0.65).setFill()
                NSRect(x: handle.midX - 1, y: handle.midY - 8, width: 2, height: 16).fill()
            }
            setAccessibilityValue("Start \(ClipSelection.timestamp(selection.start)), end \(ClipSelection.timestamp(selection.end))")
        }
        if viewport.contains(position) {
            NSColor.white.setStroke()
            let line = NSBezierPath(); line.move(to: NSPoint(x: x(for: position), y: rect.minY - 7))
            line.line(to: NSPoint(x: x(for: position), y: rect.maxY + 7)); line.lineWidth = 1.5; line.stroke()
        }
    }
    override func resetCursorRects() {
        guard enabled, let selection else { return }
        let left = max(trackRect.minX, x(for: selection.start)), right = min(trackRect.maxX, x(for: selection.end))
        if right > left { addCursorRect(NSRect(x: left, y: trackRect.minY - 5, width: right - left, height: 10), cursor: .openHand) }
        for time in [selection.start, selection.end] where viewport.contains(time) {
            addCursorRect(NSRect(x: x(for: time) - 8, y: trackRect.minY - 4, width: 16, height: trackRect.height + 8), cursor: .resizeLeftRight)
        }
    }
    override func mouseDown(with event: NSEvent) {
        guard enabled, let selection else { return }
        window?.makeFirstResponder(self)
        let point = convert(event.locationInWindow, from: nil)
        let startDistance = abs(point.x - x(for: selection.start)), endDistance = abs(point.x - x(for: selection.end))
        if min(startDistance, endDistance) <= 10 { drag = startDistance <= endDistance ? .start : .end }
        else if point.y >= trackRect.minY - 5 && point.y <= trackRect.minY + 5 && point.x >= x(for: selection.start) && point.x <= x(for: selection.end) { drag = .move }
        else { drag = .scrub }
        original = selection; originTime = time(at: point.x)
        tracking = true; onTracking?(true)
        if drag == .scrub { onScrub?(originTime) }
    }
    override func mouseDragged(with event: NSEvent) {
        guard tracking, let original else { return }
        var next = original
        let time = time(at: convert(event.locationInWindow, from: nil).x)
        switch drag {
        case .start: next.set(.start, to: time, step: step)
        case .end: next.set(.end, to: time, step: step)
        case .move: next.move(by: time - originTime)
        case .scrub: onScrub?(time); return
        }
        selection = next
        onSelection?(next, drag == .end ? max(next.start, next.end - step) : next.start)
        needsDisplay = true
    }
    override func mouseUp(with event: NSEvent) {
        guard tracking else { return }
        mouseDragged(with: event); tracking = false; original = nil; onTracking?(false)
    }
    override func keyDown(with event: NSEvent) {
        guard enabled, [123, 124].contains(event.keyCode), var next = selection else { super.keyDown(with: event); return }
        let edge: ClipSelection.Edge = drag == .end ? .end : .start
        let delta = (event.modifierFlags.contains(.shift) ? 1 : step) * (event.keyCode == 123 ? -1 : 1)
        next.set(edge, to: (edge == .start ? next.start : next.end) + delta, step: step)
        onTracking?(true); selection = next
        onSelection?(next, edge == .start ? next.start : max(next.start, next.end - step))
        onTracking?(false); needsDisplay = true
    }
    func loadFrames(media: URL?) {
        let key = "\(media?.path ?? ""):\(viewport.lowerBound):\(viewport.upperBound)"
        guard key != frameKey else { return }
        frameKey = key; generation = UUID(); pendingFrames?.cancel(); provider.cancel()
        frames = Array(repeating: nil, count: 8)
        guard let media else { return }
        let token = generation, range = viewport
        let work = DispatchWorkItem { [weak self] in self?.loadFrame(0, media: media, range: range, token: token) }
        pendingFrames = work; DispatchQueue.main.asyncAfter(deadline: .now() + 0.18, execute: work)
    }
    override func scrollWheel(with event: NSEvent) {
        let point = convert(event.locationInWindow, from: nil)
        handleScroll(deltaX: event.scrollingDeltaX, deltaY: event.scrollingDeltaY,
                     precise: event.hasPreciseScrollingDeltas, command: event.modifierFlags.contains(.command),
                     anchor: (point.x - trackRect.minX) / max(1, trackRect.width))
    }
    func handleScroll(deltaX: Double, deltaY: Double, precise: Bool, command: Bool, anchor: Double) {
        guard enabled, !tracking else { return }
        let delta = abs(deltaX) > abs(deltaY) ? deltaX : deltaY
        if command { onZoom?(delta * (precise ? 1 : 10), anchor) }
        else { onPan?(delta / max(1, trackRect.width) * (viewport.upperBound - viewport.lowerBound)) }
    }
    private func loadFrame(_ index: Int, media: URL, range: ClosedRange<Double>, token: UUID) {
        guard generation == token, index < frames.count else { return }
        let time = range.lowerBound + (Double(index) + 0.5) / 8 * (range.upperBound - range.lowerBound)
        provider.request(media: media, time: time) { [weak self] image in
            guard let self, self.generation == token else { return }
            self.frames[index] = image; self.needsDisplay = true
            self.loadFrame(index + 1, media: media, range: range, token: token)
        }
    }
    func stop() {
        if tracking { tracking = false; onTracking?(false) }
        pendingFrames?.cancel(); provider.cancel(); generation = UUID(); frameKey = ""
    }
    deinit { pendingFrames?.cancel(); provider.cancel() }
}
