import AppKit
import SwiftUI
import PlayerCore
import PlayerPresentation

/// A more substantial timeline, retaining AppKit's tracking and accessibility.
struct PlaybackSlider: NSViewRepresentable {
    var value: Double
    var duration: Double
    var media: URL?
    var previewsEnabled: Bool
    var videoStreamIndex: Int?
    var chapters: [MediaChapter] = []
    var accent: Color
    var progressHeight: Double = 8
    var controlSize: NSControl.ControlSize = .regular
    var bookmarks: [Bookmark] = []
    /// Jump, add and remove from the timeline itself; nil leaves markers display-only.
    var bookmarkActions: TimelineBookmarkActions? = nil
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
        slider.chapters = chapters
        slider.onChange = onChange
        slider.onEditingChanged = onEditingChanged
        slider.minValue = 0
        slider.maxValue = duration.isFinite && duration > 0 ? duration : 0
        // During tracking, the native thumb owns its position; queued playback
        // samples must not pull it back while the mouse is held down.
        if !slider.tracking { slider.doubleValue = min(slider.maxValue, max(0, value)) }
        (slider.cell as? PlayerSliderCell)?.accent = NSColor(accent)
        (slider.cell as? PlayerSliderCell)?.progressHeight = progressHeight
        (slider.cell as? PlayerSliderCell)?.bookmarkTimes = bookmarks.map(\.time)
        slider.bookmarks = bookmarks
        slider.bookmarkActions = bookmarkActions
        let interval = intro.flatMap { $0.isValid(duration: duration) ? $0 : nil }
        (slider.cell as? PlayerSliderCell)?.introInterval = interval
        let ending = outro.flatMap { $0.isValid(duration: duration) ? $0 : nil }
        (slider.cell as? PlayerSliderCell)?.outroInterval = ending
        let descriptions = [("Intro", interval), ("Outro", ending)].compactMap { name, range in
            range.map { "\(name) from \(clockTime($0.start)) to \(clockTime($0.end))" }
        }.joined(separator: "; ")
        slider.toolTip = descriptions.isEmpty ? nil : descriptions
        // Markers are only painted, so describe them for VoiceOver.
        let listed = bookmarks.prefix(12).map { bookmark in
            bookmark.label.map { "\(clockTime(bookmark.time)) \($0)" } ?? clockTime(bookmark.time)
        }.joined(separator: ", ")
        let marked = bookmarks.isEmpty ? "" : "Bookmarks at \(listed)" + (bookmarks.count > 12 ? " and \(bookmarks.count - 12) more" : "")
        let help = [descriptions, marked].filter { !$0.isEmpty }.joined(separator: "; ")
        slider.setAccessibilityHelp(help.isEmpty ? nil : help)
        slider.setAccessibilityValueDescription("\(clockTime(value)) of \(clockTime(duration))")
        slider.needsDisplay = true
        slider.configureHover(media: media, streamIndex: previewsEnabled ? videoStreamIndex : nil)
    }
}

struct TimelineBookmarkActions {
    var clock: (Double) -> String
    var jump: (Double) -> Void
    var add: (Double) -> Void
    var edit: (Double) -> Void
    var remove: (Double) -> Void
}

final class TimelineSlider: NSSlider {
    var bookmarks: [Bookmark] = []
    var bookmarkActions: TimelineBookmarkActions?
    private var hoveredBookmark: Bookmark?
    var onChange: ((Double) -> Void)?
    var onEditingChanged: ((Bool) -> Void)?
    private(set) var tracking = false
    private var media: URL?
    private var streamIndex: Int?
    private(set) var thumbnailSource: TimelinePreviewSource?
    var chapters: [MediaChapter] = []
    private let previewProvider = TimelinePreviewProvider()
    private var previewPanel: TimelinePreviewPanel?
    private var hoverArea: NSTrackingArea?
    private var settleRequest: DispatchWorkItem?
    private var draftInFlight = false
    private var refining = false
    private var settled = false
    private var sampleTime: Double?
    private var pointerTime = 0.0
    private var displayedTime: Double?
    private var previewAnchor = NSPoint.zero
    private var prepared = false
    private var previewApproximate = false
    private var resignObserver: NSObjectProtocol?
    /// The pointer in window coordinates. Smoke tests replace it to hover without the real pointer.
    var pointerLocation: (NSWindow) -> NSPoint = { $0.mouseLocationOutsideOfEventStream }
    private var anchoredFrame = NSRect.zero
    private var hoverWatch: Timer?

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        // inVisibleRect keeps one area current. Replacing it mid-hover drops the exit
        // that would hide the card once the timeline has moved away from the pointer.
        if hoverArea == nil {
            let area = NSTrackingArea(rect: .zero, options: [.inVisibleRect, .mouseMoved, .mouseEnteredAndExited, .activeInKeyWindow], owner: self)
            addTrackingArea(area); hoverArea = area
        }
        reconcilePreview()
    }
    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        hidePreview()
        prepared = false
        preparePreviewsIfNeeded()
        if let resignObserver { NotificationCenter.default.removeObserver(resignObserver) }
        resignObserver = window.map { window in
            NotificationCenter.default.addObserver(forName: NSWindow.didResignKeyNotification, object: window, queue: .main) { [weak self] _ in self?.hidePreview() }
        }
    }
    override func mouseEntered(with event: NSEvent) { mouseMoved(with: event) }
    override func mouseExited(with event: NSEvent) { hidePreview() }
    override func mouseMoved(with event: NSEvent) { hover(at: convert(event.locationInWindow, from: nil)) }

    private func pointerIsOver(_ point: NSPoint) -> Bool { bounds.insetBy(dx: -1, dy: -1).contains(point) }
    private func timelineFrame(in window: NSWindow) -> NSRect { window.convertToScreen(convert(bounds, to: nil)) }

    private func hover(at point: NSPoint) {
        guard isEnabled, !tracking, media != nil, let window, window.attachedSheet == nil, maxValue > 0 else { return }
        // The window also sends moves to its first responder, wherever the pointer is.
        guard pointerIsOver(point) else { hidePreview(); return }
        let track = (cell as? PlayerSliderCell)?.paintedTrackRect(flipped: isFlipped) ?? bounds
        let fraction = max(0, min(1, (point.x - track.minX) / max(1, track.width)))
        // Over a marker, preview the bookmark itself rather than a frame beside it.
        hoveredBookmark = bookmark(near: point)
        pointerTime = hoveredBookmark?.time ?? fraction * maxValue
        let panel = previewPanel ?? TimelinePreviewPanel(); previewPanel = panel
        refreshCaption()
        previewAnchor = convert(NSPoint(x: point.x, y: isFlipped ? bounds.minY : bounds.maxY), to: nil)
        anchoredFrame = timelineFrame(in: window)
        positionPreview()
        if panel.parent !== window { window.addChildWindow(panel, ordered: .above) }
        if window.isVisible { panel.orderFront(nil) }
        watchHover()
        updateSample()
    }

    /// Layout can move the timeline under a resting pointer, and no mouse event reports it.
    /// Follow the timeline, or hide the card once the pointer is no longer over it.
    private func reconcilePreview() {
        guard let window, previewPanel?.parent != nil else { return }
        let point = convert(pointerLocation(window), from: nil)
        guard isEnabled, window.attachedSheet == nil, pointerIsOver(point) else { hidePreview(); return }
        if timelineFrame(in: window) != anchoredFrame { hover(at: point) }
    }
    // A backstop while the card is up: an exit event lost for any reason must not strand it.
    private func watchHover() {
        guard hoverWatch == nil else { return }
        let timer = Timer(timeInterval: 0.25, repeats: true) { [weak self] _ in self?.reconcilePreview() }
        timer.tolerance = 0.1
        RunLoop.main.add(timer, forMode: .common); hoverWatch = timer
    }

    func configureHover(media: URL?, streamIndex: Int?) {
        let previousSize = previewPanel?.frame.size
        if self.media != media || self.streamIndex != streamIndex {
            let keepCard = self.media == media && previewPanel?.parent != nil
            if keepCard { resetRequests() } else { hidePreview() }
            self.media = media
            self.streamIndex = streamIndex
            if let media, let streamIndex { thumbnailSource = TimelinePreviewSource(media, streamIndex: streamIndex) }
            else { thumbnailSource = nil }
            prepared = false
        }
        if maxValue <= 0 || !isEnabled {
            if previewPanel?.parent != nil { hidePreview() }
            return
        }
        preparePreviewsIfNeeded()
        reconcilePreview()
        if previewPanel?.parent != nil {
            refreshCaption()
            updateSample()
            if previewPanel?.frame.size != previousSize { positionPreview() }
        }
    }
    private func preparePreviewsIfNeeded() {
        guard let source = thumbnailSource, !prepared, window != nil, maxValue > 0 else { return }
        prepared = true
        previewProvider.prepare(source: source, time: doubleValue, duration: maxValue)
    }

    private func updateSample() {
        guard let source = thumbnailSource else { return }
        let target = TimelinePreviewProvider.sampleTime(pointerTime, duration: maxValue)
        guard sampleTime != target else { return }
        sampleTime = target
        settled = false
        settleRequest?.cancel()
        if refining { previewProvider.cancel(); refining = false }
        let cached = previewProvider.cached(source: source, time: target)
        if let cached {
            displayPreview(cached, at: target, loading: !cached.isFinal)
            if cached.isFinal { return }
        } else {
            if let displayedTime, !nearPointer(displayedTime) {
                previewPanel?.display(image: nil)
                self.displayedTime = nil
                positionPreview()
            }
            previewApproximate = displayedTime != nil
            refreshCaption()
            previewPanel?.setLoading(true)
        }
        // A sweep may continually postpone refinement, but never interrupts a running draft.
        let work = DispatchWorkItem { [weak self] in
            guard let self, self.sampleTime == target else { return }
            self.settled = true
            if !self.draftInFlight { self.refine() }
        }
        settleRequest = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.09, execute: work)
        if cached == nil { requestDraft() }
    }

    private func nearPointer(_ time: Double) -> Bool {
        abs(time - pointerTime) <= max(2, maxValue * 64 / max(1, bounds.width))
    }

    private func requestDraft() {
        guard !draftInFlight, let source = thumbnailSource, let target = sampleTime else { return }
        draftInFlight = true
        previewProvider.requestProgressive(source: source, time: target, draftOnly: true) { [weak self] frame in
            guard let self, let latest = self.sampleTime else { return }
            self.draftInFlight = false
            let cached = self.previewProvider.cached(source: source, time: latest)
            if let cached {
                self.displayPreview(cached, at: latest, loading: !cached.isFinal)
                if cached.isFinal { return }
            } else if frame.image != nil && self.nearPointer(target) {
                self.displayPreview(frame, at: target, loading: true)
            }
            if self.settled { self.refine() }
            else if cached == nil && floor(target / 2) != floor(latest / 2) { self.requestDraft() }
        }
    }

    private func refine() {
        guard let source = thumbnailSource, let target = sampleTime else { return }
        refining = true
        previewProvider.requestProgressive(source: source, time: target, duration: maxValue) { [weak self] frame in
            guard let self, self.sampleTime == target else { return }
            self.refining = !frame.isFinal
            self.displayPreview(frame, at: target, loading: !frame.isFinal)
        }
    }

    private func displayPreview(_ frame: TimelinePreviewFrame, at time: Double, loading: Bool) {
        guard let panel = previewPanel else { return }
        displayedTime = frame.image == nil ? nil : time
        previewApproximate = frame.approximate || (frame.image != nil && time != sampleTime)
        panel.display(image: frame.image)
        refreshCaption()
        panel.setLoading(loading, dimImage: false)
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
    private func refreshCaption() {
        let time = pointerTime
        let cell = cell as? PlayerSliderCell
        let label = hoveredBookmark != nil ? "Bookmark · "
            : cell?.introInterval?.contains(time) == true ? "Intro · " : cell?.outroInterval?.contains(time) == true ? "Outro · " : ""
        let text = label + (previewApproximate ? "≈ " : "") + clockTime(time)
        previewPanel?.setCaption(text, chapter: hoveredBookmark?.label ?? chapters.last { $0.time <= time }?.title)
    }

    /// The bookmark whose marker is under the pointer.
    private func bookmark(near point: NSPoint) -> Bookmark? {
        guard maxValue > minValue, !bookmarks.isEmpty else { return nil }
        let track = (cell as? PlayerSliderCell)?.paintedTrackRect(flipped: isFlipped) ?? bounds
        func distance(_ bookmark: Bookmark) -> CGFloat {
            abs(track.minX + track.width * CGFloat((bookmark.time - minValue) / (maxValue - minValue)) - point.x)
        }
        return bookmarks.filter { $0.time >= minValue && $0.time <= maxValue && distance($0) <= 5 }
            .min { distance($0) < distance($1) }
    }

    override func menu(for event: NSEvent) -> NSMenu? {
        guard isEnabled, maxValue > 0, let actions = bookmarkActions else { return nil }
        hidePreview()
        let point = convert(event.locationInWindow, from: nil)
        let track = (cell as? PlayerSliderCell)?.paintedTrackRect(flipped: isFlipped) ?? bounds
        let menu = NSMenu()
        func add(_ title: String, _ action: Selector, _ time: Double) {
            let item = menu.addItem(withTitle: title, action: action, keyEquivalent: "")
            item.target = self; item.representedObject = time
        }
        if let bookmark = bookmark(near: point) {
            let title = actions.clock(bookmark.time)
            add("Go to Bookmark \(title)", #selector(jumpToBookmark(_:)), bookmark.time)
            add("Edit Bookmark…", #selector(editBookmark(_:)), bookmark.time)
            add("Remove Bookmark", #selector(removeBookmark(_:)), bookmark.time)
        } else {
            let time = Double(max(0, min(1, (point.x - track.minX) / max(1, track.width)))) * maxValue
            add("Bookmark \(clockTime(time))", #selector(addBookmark(_:)), time)
        }
        return menu
    }
    @objc private func jumpToBookmark(_ item: NSMenuItem) { (item.representedObject as? Double).map { bookmarkActions?.jump($0) } }
    @objc private func editBookmark(_ item: NSMenuItem) { (item.representedObject as? Double).map { bookmarkActions?.edit($0) } }
    @objc private func removeBookmark(_ item: NSMenuItem) { (item.representedObject as? Double).map { bookmarkActions?.remove($0) } }
    @objc private func addBookmark(_ item: NSMenuItem) { (item.representedObject as? Double).map { bookmarkActions?.add($0) } }
    private func resetRequests() {
        settleRequest?.cancel(); settleRequest = nil
        previewProvider.cancel()
        draftInFlight = false; refining = false; settled = false
        sampleTime = nil; displayedTime = nil
        previewApproximate = false
        previewPanel?.display(image: nil)
    }
    func hidePreview() {
        hoveredBookmark = nil
        hoverWatch?.invalidate(); hoverWatch = nil
        resetRequests()
        if let panel = previewPanel { panel.parent?.removeChildWindow(panel) }
        previewPanel?.orderOut(nil)
    }
    deinit {
        if let resignObserver { NotificationCenter.default.removeObserver(resignObserver) }
        hoverWatch?.invalidate(); settleRequest?.cancel(); previewProvider.cancel(); previewPanel?.close()
    }


    @objc func changed() { onChange?(doubleValue) }

    override func mouseDown(with event: NSEvent) {
        guard isEnabled else { return }
        hidePreview()
        let start = convert(event.locationInWindow, from: nil)
        let clicked = bookmarkActions == nil ? nil : bookmark(near: start)
        tracking = true
        onEditingChanged?(true)
        defer {
            tracking = false
            onEditingChanged?(false)
        }
        super.mouseDown(with: event)
        // A click on a marker lands exactly on its bookmark; a drag scrubs as usual.
        if let clicked, let window, abs(convert(window.mouseLocationOutsideOfEventStream, from: nil).x - start.x) < 3 {
            doubleValue = clicked.time
            onChange?(clicked.time)
        }
    }
}
