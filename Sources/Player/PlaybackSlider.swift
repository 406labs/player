import AppKit
import SwiftUI

/// A more substantial timeline, retaining AppKit's tracking and accessibility.
struct PlaybackSlider: NSViewRepresentable {
    var value: Double
    var duration: Double
    var media: URL?
    var previewsEnabled: Bool
    var accent: Color
    var onChange: (Double) -> Void
    var onEditingChanged: (Bool) -> Void

    func makeNSView(context: Context) -> TimelineSlider {
        let slider = TimelineSlider()
        slider.cell = TimelineCell()
        slider.isContinuous = true
        slider.target = slider
        slider.action = #selector(TimelineSlider.changed)
        slider.setAccessibilityLabel("Playback position")
        return slider
    }

    func updateNSView(_ slider: TimelineSlider, context: Context) {
        if slider.media != media || slider.previewsEnabled != previewsEnabled { slider.hidePreview() }
        slider.media = media; slider.previewsEnabled = previewsEnabled
        slider.onChange = onChange
        slider.onEditingChanged = onEditingChanged
        slider.minValue = 0
        slider.maxValue = max(1, duration)
        // During tracking, the native thumb owns its position; queued playback
        // samples must not pull it back while the mouse is held down.
        if !slider.tracking { slider.doubleValue = min(slider.maxValue, max(0, value)) }
        (slider.cell as? TimelineCell)?.accent = NSColor(accent)
        slider.setAccessibilityValueDescription("\(clockTime(value)) of \(clockTime(duration))")
        slider.needsDisplay = true
    }
}

final class TimelineSlider: NSSlider {
    var onChange: ((Double) -> Void)?
    var onEditingChanged: ((Bool) -> Void)?
    private(set) var tracking = false
    var media: URL?
    var previewsEnabled = true
    private let previewProvider = TimelinePreviewProvider()
    private var previewPanel: TimelinePreviewPanel?
    private var hoverArea: NSTrackingArea?
    private var hoverRequest: DispatchWorkItem?
    private var hoverID = UUID()
    private var previewBucket: Int?
    private var previewTime: Double = 0
    private var previewAnchor = NSPoint.zero
    private var previewInFlight = false
    private var resignObserver: NSObjectProtocol?

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let hoverArea { removeTrackingArea(hoverArea) }
        let area = NSTrackingArea(rect: .zero, options: [.inVisibleRect, .mouseMoved, .mouseEnteredAndExited, .activeInKeyWindow], owner: self)
        addTrackingArea(area); hoverArea = area
    }
    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        hidePreview()
        if let resignObserver { NotificationCenter.default.removeObserver(resignObserver) }
        resignObserver = window.map { window in
            NotificationCenter.default.addObserver(forName: NSWindow.didResignKeyNotification, object: window, queue: .main) { [weak self] _ in self?.hidePreview() }
        }
    }
    override func mouseEntered(with event: NSEvent) { mouseMoved(with: event) }
    override func mouseExited(with event: NSEvent) { hidePreview() }
    override func mouseMoved(with event: NSEvent) {
        guard !tracking, previewsEnabled, media != nil, let window, window.attachedSheet == nil, maxValue > 1 else { return }
        let point = convert(event.locationInWindow, from: nil)
        let track = (cell as? NSSliderCell)?.barRect(flipped: isFlipped) ?? bounds
        let fraction = max(0, min(1, (point.x - track.minX) / max(1, track.width)))
        let time = fraction * maxValue
        let panel = previewPanel ?? TimelinePreviewPanel(); previewPanel = panel
        panel.timestamp.stringValue = clockTime(time)
        previewAnchor = convert(NSPoint(x: point.x, y: isFlipped ? bounds.minY : bounds.maxY), to: nil)
        positionPreview()
        if panel.parent !== window { window.addChildWindow(panel, ordered: .above) }
        if window.isVisible { panel.orderFront(nil) }
        let bucket = Int(time)
        guard previewBucket != bucket else { return }
        previewBucket = bucket
        previewTime = min(time, max(0, maxValue - 0.1))
        panel.setLoading(true)
        schedulePreview()
    }
    private func positionPreview() {
        guard let window, let panel = previewPanel else { return }
        var origin = window.convertPoint(toScreen: previewAnchor)
        let screen = window.screen?.visibleFrame ?? window.frame
        let limits = window.convertToScreen(window.contentLayoutRect).intersection(screen).insetBy(dx: 8, dy: 0)
        origin.x = min(limits.maxX - panel.frame.width, max(limits.minX, origin.x - panel.frame.width / 2))
        origin.y = min(screen.maxY - panel.frame.height, origin.y + 10)
        panel.setFrameOrigin(origin)
    }
    private func schedulePreview() {
        guard hoverRequest == nil, !previewInFlight, let media else { return }
        let id = hoverID
        let request = DispatchWorkItem { [weak self] in
            guard let self, self.hoverID == id else { return }
            self.hoverRequest = nil; self.previewInFlight = true
            let bucket = self.previewBucket
            self.previewProvider.request(media: media, time: self.previewTime) { [weak self] image in
                guard let self, self.hoverID == id else { return }
                self.previewInFlight = false
                if self.previewBucket == bucket {
                    self.previewPanel?.display(image: image)
                    self.positionPreview()
                } else { self.schedulePreview() }
            }
        }
        hoverRequest = request
        // Coalesce movement without repeatedly killing an almost-decoded frame.
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.08, execute: request)
    }
    func hidePreview() {
        previewBucket = nil
        previewInFlight = false
        hoverID = UUID(); hoverRequest?.cancel(); hoverRequest = nil; previewProvider.cancel()
        if let panel = previewPanel { panel.parent?.removeChildWindow(panel) }
        previewPanel?.orderOut(nil)
        previewPanel?.display(image: nil)
    }
    deinit {
        if let resignObserver { NotificationCenter.default.removeObserver(resignObserver) }
        hoverRequest?.cancel(); previewProvider.cancel(); previewPanel?.close()
    }


    @objc func changed() { onChange?(doubleValue) }

    override func mouseDown(with event: NSEvent) {
        guard isEnabled else { return }
        hidePreview()
        tracking = true
        onEditingChanged?(true)
        defer {
            tracking = false
            onEditingChanged?(false)
        }
        super.mouseDown(with: event)
    }
}

private final class TimelineCell: NSSliderCell {
    var accent = NSColor.controlAccentColor

    override func drawBar(inside rect: NSRect, flipped: Bool) {
        let track = NSRect(x: rect.minX, y: rect.midY - 4, width: rect.width, height: 8)
        NSColor.labelColor.withAlphaComponent(0.18).setFill()
        NSBezierPath(roundedRect: track, xRadius: 4, yRadius: 4).fill()
        let fraction = maxValue > minValue ? (doubleValue - minValue) / (maxValue - minValue) : 0
        let fill = NSRect(x: track.minX, y: track.minY, width: track.width * min(1, max(0, fraction)), height: track.height)
        accent.setFill()
        NSBezierPath(roundedRect: fill, xRadius: 4, yRadius: 4).fill()
    }
}
