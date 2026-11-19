import AppKit
import SwiftUI
import PlayerCore

/// A more substantial timeline, retaining AppKit's tracking and accessibility.
struct PlaybackSlider: NSViewRepresentable {
    var value: Double
    var duration: Double
    var media: URL?
    var previewsEnabled: Bool
    var accent: Color
    var progressHeight: Double = 8
    var controlSize: NSControl.ControlSize = .regular
    var bookmarks: [Double] = []
    var intro: IntroInterval? = nil
    var outro: IntroInterval? = nil
    var onChange: (Double) -> Void
    var onEditingChanged: (Bool) -> Void

    func makeNSView(context: Context) -> TimelineSlider {
        let slider = TimelineSlider()
        slider.cell = PlayerSliderCell()
        slider.isContinuous = true
        slider.target = slider
        slider.action = #selector(TimelineSlider.changed)
        slider.setAccessibilityLabel("Playback position")
        return slider
    }

    func updateNSView(_ slider: TimelineSlider, context: Context) {
        slider.isEnabled = context.environment.isEnabled
        slider.controlSize = controlSize
        slider.focusRingType = .none
        if slider.media != media || slider.previewsEnabled != previewsEnabled { slider.hidePreview() }
        slider.media = media; slider.previewsEnabled = previewsEnabled
        slider.onChange = onChange
        slider.onEditingChanged = onEditingChanged
        slider.minValue = 0
        slider.maxValue = max(1, duration)
        // During tracking, the native thumb owns its position; queued playback
        // samples must not pull it back while the mouse is held down.
        if !slider.tracking { slider.doubleValue = min(slider.maxValue, max(0, value)) }
        (slider.cell as? PlayerSliderCell)?.accent = NSColor(accent)
        (slider.cell as? PlayerSliderCell)?.progressHeight = progressHeight
        (slider.cell as? PlayerSliderCell)?.bookmarkTimes = bookmarks
        let interval = intro.flatMap { $0.isValid(duration: duration) ? $0 : nil }
        (slider.cell as? PlayerSliderCell)?.introInterval = interval
        let ending = outro.flatMap { $0.isValid(duration: duration) ? $0 : nil }
        (slider.cell as? PlayerSliderCell)?.outroInterval = ending
        let descriptions = [("Intro", interval), ("Outro", ending)].compactMap { name, range in
            range.map { "\(name) from \(clockTime($0.start)) to \(clockTime($0.end))" }
        }.joined(separator: "; ")
        slider.toolTip = descriptions.isEmpty ? nil : descriptions
        slider.setAccessibilityHelp(descriptions.isEmpty ? nil : descriptions)
        slider.setAccessibilityValueDescription("\(clockTime(value)) of \(clockTime(duration))")
        slider.needsDisplay = true
        slider.preparePreviewsIfNeeded()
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
    private var preparedMedia: URL?
    private var previewApproximate = false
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
        preparedMedia = nil
        preparePreviewsIfNeeded()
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
        let track = (cell as? PlayerSliderCell)?.paintedTrackRect(flipped: isFlipped) ?? bounds
        let fraction = max(0, min(1, (point.x - track.minX) / max(1, track.width)))
        let time = fraction * maxValue
        let panel = previewPanel ?? TimelinePreviewPanel(); previewPanel = panel
        panel.timestamp.stringValue = previewTimestamp(time)
        previewAnchor = convert(NSPoint(x: point.x, y: isFlipped ? bounds.minY : bounds.maxY), to: nil)
        positionPreview()
        if panel.parent !== window { window.addChildWindow(panel, ordered: .above) }
        if window.isVisible { panel.orderFront(nil) }
        let bucket = Int(time)
        guard previewBucket != bucket else { return }
        previewBucket = bucket
        previewTime = min(time, max(0, maxValue - 0.1))
        hoverID = UUID(); hoverRequest?.cancel(); hoverRequest = nil; previewProvider.cancel()
        if let media, let cached = previewProvider.cached(media: media, time: previewTime) {
            displayPreview(cached)
        } else {
            previewApproximate = true
            panel.timestamp.stringValue = previewTimestamp(time)
            panel.setLoading(true)
        }
        schedulePreview()
    }
    func preparePreviewsIfNeeded() {
        guard previewsEnabled else { preparedMedia = nil; return }
        guard let media, window != nil, maxValue > 1, preparedMedia != media else { return }
        preparedMedia = media
        previewProvider.prepare(media: media, time: doubleValue, duration: maxValue)
    }
    private func displayPreview(_ frame: TimelinePreviewFrame) {
        guard let panel = previewPanel else { return }
        previewApproximate = frame.approximate
        panel.display(image: frame.image)
        panel.timestamp.stringValue = previewTimestamp(previewTime)
        panel.setLoading(!frame.isFinal, dimImage: false)
        positionPreview()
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
    private func previewTimestamp(_ time: Double) -> String {
        let cell = cell as? PlayerSliderCell
        let label = cell?.introInterval?.contains(time) == true ? "Intro · " : cell?.outroInterval?.contains(time) == true ? "Outro · " : ""
        return label + (previewApproximate ? "≈ " : "") + clockTime(time)
    }
    private func schedulePreview() {
        guard hoverRequest == nil, let media else { return }
        let id = hoverID
        let request = DispatchWorkItem { [weak self] in
            guard let self, self.hoverID == id else { return }
            self.hoverRequest = nil
            self.previewProvider.requestProgressive(media: media, time: self.previewTime, duration: self.maxValue) { [weak self] frame in
                guard let self, self.hoverID == id else { return }
                self.displayPreview(frame)
            }
        }
        hoverRequest = request
        // Cached drafts display immediately; coalesce only uncached decoder work.
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.035, execute: request)
    }
    func hidePreview() {
        previewBucket = nil
        previewApproximate = false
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
