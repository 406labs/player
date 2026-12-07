import SwiftUI
import PlayerCore
import PlayerPresentation

struct VisualSubtitleDrawer: View {
    let model: PlayerModel
    let visibility: HUDVisibility
    var body: some View {
        SubtitlePanePresentation(visibility: visibility, axis: .vertical) {
            VStack(spacing: 0) {
                Color.primary.opacity(0.09).frame(height: 1)
                VisualSubtitleTimeline(model: model)
            }
        }
    }
}

struct VisualSubtitleTimeline: View {
    @Bindable var model: PlayerModel
    @ObservedObject var preferences = PlayerPreferences.shared
    private let provider = StateObject(wrappedValue: SubtitleWaveformProvider())
    private let rangeStart = State(initialValue: 0.0)
    private let span = State(initialValue: 30.0)
    private let following = State(initialValue: true)
    private let snapping = State(initialValue: true)
    private let dragging = State(initialValue: false)
    private var requestKey: String {
        "\(model.mediaSession):\(model.selectedAudioID):\(model.audioDelay):\(rangeStart.wrappedValue):\(span.wrappedValue)"
    }

    var body: some View {
        PlaybackProgressReader(progress: model.playbackProgress, enabled: model.showVisualSubtitleSync || model.visualSubtitlePanelVisibility.isAnimating) {
            timelineContent
        }
    }
    private var timelineContent: some View {
        VStack(spacing: 8) {
            HStack(spacing: 10) {
                Label("Visual Subtitle Sync", systemImage: "waveform").font(.headline).fixedSize()
                Text("—").foregroundStyle(.secondary)
                Text(model.audioTracks.first(where: { $0.id == model.selectedAudioID })?.title ?? "No audio track")
                    .font(.system(size: 11)).foregroundStyle(.secondary).lineLimit(1)
                Spacer(minLength: 8)
                Button { model.undoVisualSubtitleSync() } label: { Label("Undo shift", systemImage: "arrow.uturn.backward") }
                    .disabled(!model.canUndoVisualSubtitleSync || dragging.wrappedValue)
                    .help("Restore the timing before your last shift")
                Button { model.showVisualSubtitleSync = false } label: { Image(systemName: "xmark") }
                    .buttonStyle(SubtitleButtonStyle(iconOnly: true)).help("Close visual sync")
                    .accessibilityLabel("Close visual sync")
            }.font(.system(size: 11)).buttonStyle(SubtitleButtonStyle())
            HStack(spacing: 8) {
                Button { pan(-span.wrappedValue * 0.75) } label: { Image(systemName: "chevron.left") }
                    .buttonStyle(SubtitleButtonStyle(iconOnly: true)).accessibilityLabel("Earlier section")
                    .disabled(rangeStart.wrappedValue <= 0 || dragging.wrappedValue).help("Earlier section")
                Button { pan(span.wrappedValue * 0.75) } label: { Image(systemName: "chevron.right") }
                    .buttonStyle(SubtitleButtonStyle(iconOnly: true)).accessibilityLabel("Later section")
                    .disabled(rangeStart.wrappedValue + span.wrappedValue >= model.duration || dragging.wrappedValue).help("Later section")
                Button { following.wrappedValue = true; center(on: model.position) } label: {
                    Label("Center on cursor", systemImage: "scope")
                }.disabled(dragging.wrappedValue).help("Show the current playback position in the timeline")
                Button {
                    if let cue = model.selectedCue { following.wrappedValue = false; center(on: model.sync.videoTime(for: cue.start)) }
                } label: { Label("Show selected line", systemImage: "captions.bubble") }
                    .disabled(model.selectedCue == nil || dragging.wrappedValue)
                    .help("Bring the selected subtitle into view without moving playback")
                Toggle("Follow cursor", isOn: following.projectedValue).toggleStyle(.checkbox).disabled(dragging.wrappedValue)
                Toggle("Snap", isOn: snapping.projectedValue).toggleStyle(.checkbox)
                    .help("Snap line boundaries to the cursor or sound onsets. Hold Option to bypass.")
                Spacer(minLength: 8)
                Text(String(format: "%.1f s", span.wrappedValue)).monospacedDigit().frame(width: 48, alignment: .trailing)
                Text("⌘ scroll to zoom").foregroundStyle(.secondary).fixedSize()
            }.font(.system(size: 11)).buttonStyle(SubtitleButtonStyle()).controlSize(.small)
            ZStack(alignment: .topLeading) {
                SubtitleTimelineSurface(model: model, waveform: provider.wrappedValue.waveform,
                    start: rangeStart.wrappedValue, span: span.wrappedValue, snapping: snapping.wrappedValue,
                    accent: NSColor(preferences.accentColor), foreground: NSColor(preferences.currentPalette.foreground),
                    onPan: pan, onZoom: zoom, onDragging: { dragging.wrappedValue = $0 })
                if provider.wrappedValue.loading && provider.wrappedValue.waveform == nil {
                    Text("Loading audio waveform…").font(.caption).padding(8).allowsHitTesting(false)
                } else if let message = provider.wrappedValue.message {
                    Text(message).font(.caption).foregroundStyle(.secondary).padding(8).allowsHitTesting(false)
                }
            }.frame(height: 174).background(Color.primary.opacity(0.035), in: RoundedRectangle(cornerRadius: 6))
            HStack {
                Text(model.cues.isEmpty ? model.transcriptStatus : "Drag: all lines · ⌘ drag: this line + later · Drag audio to seek")
                    .lineLimit(1)
                Spacer(minLength: 6)
                Text(String(format: "Delay %+.2f s", model.sync.offset)).monospacedDigit().foregroundStyle(preferences.accentColor)
                if abs(model.sync.rate - 1) > 0.0001 { Text(String(format: "Rate %.4f×", model.sync.rate)).monospacedDigit() }
                Text("⌥ bypass snap · Esc cancel").fixedSize()
            }.font(.system(size: 10)).foregroundStyle(.secondary)
        }
        .padding(12).background(preferences.surface)
        .onAppear { center(on: model.position) }
        .onChange(of: requestKey, initial: true) { _, _ in loadWaveform() }
        .onChange(of: model.mediaSession) { _, _ in following.wrappedValue = true; center(on: model.position) }
        .onChange(of: model.position) { _, position in
            guard model.showVisualSubtitleSync, following.wrappedValue, !dragging.wrappedValue else { return }
            if position < rangeStart.wrappedValue || position > rangeStart.wrappedValue + span.wrappedValue * 0.9 { center(on: position) }
        }
        .onChange(of: following.wrappedValue) { _, enabled in if enabled { center(on: model.position) } }
        .onChange(of: model.showVisualSubtitleSync) { _, visible in
            if visible {
                if following.wrappedValue { center(on: model.position) }
                loadWaveform()
            } else { provider.wrappedValue.cancel() }
        }
        .onDisappear { provider.wrappedValue.cancel() }
    }

    private func center(on time: Double) {
        rangeStart.wrappedValue = VisualSubtitleTiming.rangeStart(center: time, span: span.wrappedValue, duration: model.duration)
    }
    private func pan(_ seconds: Double) {
        guard !dragging.wrappedValue else { return }
        following.wrappedValue = false
        center(on: rangeStart.wrappedValue + span.wrappedValue / 2 + seconds)
    }
    private func zoom(_ delta: Double, _ anchor: Double) {
        guard !dragging.wrappedValue else { return }
        following.wrappedValue = false
        let range = VisualSubtitleTiming.zoomedRange(start: rangeStart.wrappedValue, span: span.wrappedValue,
                                                     delta: delta, anchor: anchor, duration: model.duration)
        span.wrappedValue = range.span; rangeStart.wrappedValue = range.start
    }
    private func loadWaveform() {
        guard model.showVisualSubtitleSync, let media = model.media else { return }
        provider.wrappedValue.load(media: media, track: model.audioTracks.first { $0.id == model.selectedAudioID },
                                  start: rangeStart.wrappedValue, span: span.wrappedValue, audioDelay: model.audioDelay,
                                  mediaSession: model.mediaSession)
    }
}

private struct SubtitleTimelineSurface: NSViewRepresentable {
    let model: PlayerModel
    let waveform: AudioWaveform?
    let start: Double
    let span: Double
    let snapping: Bool
    let accent: NSColor
    let foreground: NSColor
    let onPan: (Double) -> Void
    let onZoom: (Double, Double) -> Void
    let onDragging: (Bool) -> Void

    func makeNSView(context: Context) -> SubtitleTimelineCanvas { SubtitleTimelineCanvas() }
    func updateNSView(_ view: SubtitleTimelineCanvas, context: Context) {
        view.configure(model: model, waveform: waveform, start: start, span: span, snapping: snapping,
                       accent: accent, foreground: foreground, onPan: onPan, onZoom: onZoom, onDragging: onDragging)
    }
    static func dismantleNSView(_ view: SubtitleTimelineCanvas, coordinator: ()) {
        view.cancelDrag()
        if view.window?.firstResponder === view { view.window?.makeFirstResponder(nil) }
    }
}

final class SubtitleTimelineCanvas: NSView {
    private weak var model: PlayerModel?
    private var waveform: AudioWaveform?
    private var start = 0.0, span = 30.0
    private var snapping = true
    private var accent = NSColor.controlAccentColor, foreground = NSColor.labelColor
    private var onPan: (Double) -> Void = { _ in }
    private var onZoom: (Double, Double) -> Void = { _, _ in }
    private var onDragging: (Bool) -> Void = { _ in }
    private struct Drag {
        let point: NSPoint
        let cue: SubtitleCue
        let original: SubtitleSync
        let session: UUID
        let track: Int
        let following: Bool
        var offset: Double
        var snap: Double?
        var moved = false
    }
    private var drag: Drag?
    private struct CursorDrag {
        let session: UUID
        let originalTime: Double
        let grabOffset: CGFloat
    }
    private var cursorDrag: CursorDrag?
    var isDragging: Bool { drag != nil || cursorDrag != nil }
    var visibleRange: (start: Double, span: Double) { (start, span) }
    override var isFlipped: Bool { true }
    override var acceptsFirstResponder: Bool { true }
    override var mouseDownCanMoveWindow: Bool { false }

    override init(frame: NSRect) {
        super.init(frame: frame)
        identifier = NSUserInterfaceItemIdentifier("subtitle.visual-timeline")
        setAccessibilityElement(true)
        setAccessibilityRole(.group)
        setAccessibilityLabel("Visual subtitle timing")
        setAccessibilityHelp("Drag a subtitle to shift all lines. Command-drag shifts that line and later lines. Left or Right shifts by a tenth of a second; Command limits this to the selected and later lines. Hold Shift for a hundredth. Escape cancels a drag.")
    }
    convenience init() { self.init(frame: .zero) }
    required init?(coder: NSCoder) { fatalError("init(coder:) is not supported") }

    func configure(model: PlayerModel, waveform: AudioWaveform?, start: Double, span: Double, snapping: Bool,
                   accent: NSColor, foreground: NSColor, onPan: @escaping (Double) -> Void,
                   onZoom: @escaping (Double, Double) -> Void, onDragging: @escaping (Bool) -> Void) {
        self.model = model
        if !model.showVisualSubtitleSync, window?.firstResponder === self { window?.makeFirstResponder(nil) }
        if let drag, !model.showVisualSubtitleSync || drag.session != model.mediaSession || drag.track != model.selectedSubtitleID || drag.original != model.sync
            || self.start != start || self.span != span { cancelDrag() }
        if let cursorDrag, !model.showVisualSubtitleSync || cursorDrag.session != model.mediaSession
            || self.start != start || self.span != span { cancelDrag() }
        self.waveform = waveform; self.start = start; self.span = span; self.snapping = snapping
        self.accent = accent; self.foreground = foreground; self.onPan = onPan; self.onZoom = onZoom; self.onDragging = onDragging
        setAccessibilityValue(String(format: "Subtitle delay %+.2f seconds", model.sync.offset))
        window?.invalidateCursorRects(for: self)
        needsDisplay = true
    }
    private func x(_ time: Double) -> CGFloat { (time - start) / span * bounds.width }
    private func time(_ x: CGFloat) -> Double { start + x / max(1, bounds.width) * span }
    private var cursorHitRect: NSRect? {
        guard let model, model.position >= start, model.position <= start + span else { return nil }
        return NSRect(x: x(model.position) - 6, y: 18, width: 14, height: 142).intersection(bounds)
    }
    private var displayedSync: SubtitleSync {
        guard let model else { return .init() }
        guard let drag else { return model.sync }
        var value = drag.original
        let delta = drag.offset - (value.offset + value.shift(at: drag.cue.start))
        if drag.following { value.shiftFollowing(from: drag.cue.start, by: delta) }
        else { value.offset += delta }
        return value
    }
    private func blocks() -> [(SubtitleCue, NSRect)] {
        guard let model else { return [] }
        let sync = displayedSync
        var laneEnds = [Double](repeating: -.infinity, count: 3)
        return model.cues.compactMap { cue in
            let a = sync.videoTime(for: cue.start), b = sync.videoTime(for: cue.end, cueStart: cue.start)
            guard b >= start, a <= start + span else { return nil }
            let lane = laneEnds.firstIndex(where: { $0 <= a }) ?? 2
            laneEnds[lane] = b
            return (cue, NSRect(x: x(a), y: CGFloat(92 + lane * 23), width: max(3, x(b) - x(a)), height: 21))
        }
    }
    override func draw(_ dirtyRect: NSRect) {
        guard let model else { return }
        NSBezierPath(rect: bounds).addClip()
        let tick = span <= 10 ? 1.0 : span <= 30 ? 5.0 : span <= 60 ? 10.0 : 20.0
        for time in stride(from: ceil(start / tick) * tick, through: start + span, by: tick) {
            let position = x(time)
            foreground.withAlphaComponent(0.09).setFill()
            NSRect(x: position, y: 21, width: 1, height: 138).fill()
            label(clockTime(time), at: NSPoint(x: min(position + 4, bounds.width - 46), y: 4), color: foreground.withAlphaComponent(0.65), size: 10)
        }
        if let waveform, !waveform.peaks.isEmpty {
            let path = NSBezierPath(); path.lineWidth = 1
            for pixel in stride(from: 0, to: Int(bounds.width), by: 2) {
                let a = Int(floor((time(CGFloat(pixel)) - waveform.start) / waveform.interval))
                let b = Int(ceil((time(CGFloat(pixel + 2)) - waveform.start) / waveform.interval))
                let lo = max(0, a), hi = min(waveform.peaks.count, max(a + 1, b))
                guard lo < hi else { continue }
                // Fixed amplitude scale prevents cached ranges from pulsing in
                // height as a louder or quieter section enters the buffer.
                let amplitude = CGFloat(sqrt(waveform.peaks[lo..<hi].max() ?? 0)) * 26
                path.move(to: NSPoint(x: CGFloat(pixel), y: 56 - max(0.5, amplitude)))
                path.line(to: NSPoint(x: CGFloat(pixel), y: 56 + max(0.5, amplitude)))
            }
            foreground.withAlphaComponent(0.6).setStroke(); path.stroke()
        }
        for (cue, rect) in blocks() {
            let selected = cue.id == model.selectedCueID
            let affected = drag.map { $0.moved && (!$0.following || cue.start >= $0.cue.start) } ?? false
            accent.withAlphaComponent(selected ? 0.85 : affected ? 0.5 : 0.28).setFill()
            NSBezierPath(roundedRect: rect, xRadius: 4, yRadius: 4).fill()
            NSGraphicsContext.saveGraphicsState(); NSBezierPath(rect: rect.insetBy(dx: 4, dy: 0)).addClip()
            label(cue.plainText.replacingOccurrences(of: "\n", with: " "), at: NSPoint(x: max(0, rect.minX) + 6, y: rect.minY + 3),
                  color: selected ? NSColor(PlayerPreferences.shared.accentForeground) : foreground, size: 10)
            NSGraphicsContext.restoreGraphicsState()
        }
        if let snapped = drag?.snap {
            accent.setFill(); NSRect(x: x(snapped), y: 23, width: 1, height: 136).fill()
        }
        if model.position >= start, model.position <= start + span {
            accent.setFill(); NSRect(x: x(model.position), y: 21, width: 2, height: 138).fill()
        }
        if let drag {
            let suffix = drag.snap == nil ? "Release to apply · Esc to cancel" : "Snapped · Release to apply"
            let delta = drag.offset - drag.original.offset - drag.original.shift(at: drag.cue.start)
            label(String(format: "%@ · %+.2f s · %@", drag.following ? "This line + later" : "All lines", delta, suffix),
                  at: NSPoint(x: 6, y: 160), color: accent, size: 10)
        }
        if window?.firstResponder === self {
            accent.withAlphaComponent(0.6).setStroke()
            NSBezierPath(roundedRect: bounds.insetBy(dx: 1, dy: 1), xRadius: 6, yRadius: 6).stroke()
        }
    }
    private func label(_ text: String, at point: NSPoint, color: NSColor, size: CGFloat) {
        (text as NSString).draw(at: point, withAttributes: [.font: NSFont.systemFont(ofSize: size), .foregroundColor: color])
    }
    override func resetCursorRects() {
        super.resetCursorRects()
        guard model?.showVisualSubtitleSync == true else { return }
        addCursorRect(NSRect(x: 0, y: 0, width: bounds.width, height: 90), cursor: .crosshair)
        for (_, rect) in blocks() { addCursorRect(rect.intersection(bounds), cursor: .openHand) }
        if let cursorHitRect { addCursorRect(cursorHitRect, cursor: .resizeLeftRight) }
    }
    override func mouseDown(with event: NSEvent) {
        guard let model, model.showVisualSubtitleSync else { return }
        window?.makeFirstResponder(self)
        let point = convert(event.locationInWindow, from: nil)
        let grabsCursor = cursorHitRect?.contains(point) == true
        if (grabsCursor || point.y < 90), model.loaded, model.duration > 0 {
            cursorDrag = CursorDrag(session: model.mediaSession, originalTime: model.position,
                                    grabOffset: grabsCursor ? point.x - x(model.position) : 0)
            onDragging(true)
            model.setScrubbing(true)
            if !grabsCursor { scrubCursor(at: point) }
        } else if let (cue, _) = blocks().last(where: { $0.1.contains(point) }) {
            model.selectedCueID = cue.id
            if event.clickCount == 2 { model.seek(model.sync.videoTime(for: cue.start)); return }
            drag = Drag(point: point, cue: cue, original: model.sync, session: model.mediaSession,
                        track: model.selectedSubtitleID, following: event.modifierFlags.contains(.command),
                        offset: model.sync.offset + model.sync.shift(at: cue.start))
            onDragging(true)
        }
        needsDisplay = true
    }
    override func mouseDragged(with event: NSEvent) {
        if cursorDrag != nil {
            scrubCursor(at: convert(event.locationInWindow, from: nil)); return
        }
        guard let model, var drag else { return }
        guard drag.session == model.mediaSession, drag.track == model.selectedSubtitleID, drag.original == model.sync else { cancelDrag(); return }
        let point = convert(event.locationInWindow, from: nil)
        let delta = point.x - drag.point.x
        guard abs(delta) >= 3 || drag.moved else { return }
        drag.moved = true
        let proposed = drag.original.offset + drag.original.shift(at: drag.cue.start) + delta / max(1, bounds.width) * span
        let targets = (waveform?.onsets ?? []) + [model.position]
        let snap = VisualSubtitleTiming.snappedOffset(proposed: proposed, cue: drag.cue, rate: drag.original.rate,
            targets: targets, tolerance: snapping && !event.modifierFlags.contains(.option) ? 8 / max(1, Double(bounds.width)) * span : 0)
        drag.offset = snap.offset; drag.snap = snap.target
        self.drag = drag; needsDisplay = true
    }
    override func mouseUp(with event: NSEvent) {
        if cursorDrag != nil {
            scrubCursor(at: convert(event.locationInWindow, from: nil))
            finishCursorDrag(cancelled: false)
            return
        }
        guard let drag, let model else { return }
        let valid = drag.session == model.mediaSession && drag.track == model.selectedSubtitleID && drag.original == model.sync
        let value = displayedSync
        cancelDrag()
        if drag.moved && valid { model.applyVisualSubtitleSync(value) }
    }
    func cancelDrag() {
        if cursorDrag != nil { finishCursorDrag(cancelled: true) }
        guard drag != nil else { return }
        drag = nil; onDragging(false); needsDisplay = true
    }
    private func scrubCursor(at point: NSPoint) {
        guard let model, let cursorDrag else { return }
        guard cursorDrag.session == model.mediaSession, model.isSeeking else { cancelDrag(); return }
        model.scrub(to: time(min(bounds.width, max(0, point.x - cursorDrag.grabOffset))))
        needsDisplay = true
    }
    private func finishCursorDrag(cancelled: Bool) {
        guard let cursorDrag else { return }
        self.cursorDrag = nil
        if let model, cursorDrag.session == model.mediaSession, model.isSeeking {
            if cancelled { model.scrub(to: cursorDrag.originalTime) }
            model.setScrubbing(false)
        }
        onDragging(false); needsDisplay = true
    }
    override func cancelOperation(_ sender: Any?) { cancelDrag() }
    override func keyDown(with event: NSEvent) {
        guard model?.showVisualSubtitleSync == true else { super.keyDown(with: event); return }
        if event.keyCode == 53 { cancelDrag(); return }
        if (event.keyCode == 123 || event.keyCode == 124), let model, let cue = model.selectedCue, !isDragging {
            var sync = model.sync
            let delta = (event.keyCode == 123 ? -1.0 : 1.0) * (event.modifierFlags.contains(.shift) ? 0.01 : 0.1)
            if event.modifierFlags.contains(.command) { sync.shiftFollowing(from: cue.start, by: delta) }
            else { sync.offset += delta }
            model.applyVisualSubtitleSync(sync); return
        }
        super.keyDown(with: event)
    }
    override func scrollWheel(with event: NSEvent) {
        let point = convert(event.locationInWindow, from: nil)
        handleScroll(deltaX: event.scrollingDeltaX, deltaY: event.scrollingDeltaY,
                     precise: event.hasPreciseScrollingDeltas, command: event.modifierFlags.contains(.command),
                     anchor: point.x / max(1, bounds.width))
    }
    func handleScroll(deltaX: Double, deltaY: Double, precise: Bool, command: Bool, anchor: Double) {
        guard model?.showVisualSubtitleSync == true, !isDragging else { return }
        let delta = abs(deltaX) > abs(deltaY) ? deltaX : deltaY
        if command { onZoom(delta * (precise ? 1 : 10), anchor) }
        else { onPan(delta / max(1, bounds.width) * span) }
    }
}
