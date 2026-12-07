import AppKit
import Combine
import SwiftUI
import PlayerPresentation

/// Move the existing renderer between windows; never create a second mpv session.
final class PictureInPictureController: NSObject, NSWindowDelegate {
    private let model: PlayerModel
    private weak var mainWindow: NSWindow?
    private weak var container: VideoContainer?
    private var originalFullscreen: (() -> Void)?
    private var appearanceSubscription: AnyCancellable?
    private var aspectTimer: Timer?
    private var hidMainWindow = false
    private(set) var window: NSPanel?
    var video: VideoView? { container?.video }
    private var hiddenTest: Bool { CommandLine.arguments.contains("--headless") }

    init(model: PlayerModel, window: NSWindow) {
        self.model = model; mainWindow = window
        super.init()
        appearanceSubscription = PlayerPreferences.shared.objectWillChange.receive(on: RunLoop.main).sink { [weak self] _ in
            self?.window?.appearance = PlayerPreferences.shared.nativeAppearance
        }
        ObservationBridge(scheduler: RunLoopScheduler.shared).bind({ [weak model] in (model?.tracks ?? [], model?.media) }) { [weak self] tracks, media in
            guard let self, self.window != nil else { return }
            if media == nil || (!tracks.isEmpty && !tracks.contains(where: { $0.kind == "video" })) {
                self.stop(activateMain: false)
            } else if !tracks.isEmpty { self.updateAspectRatio() }
        }
    }
    deinit { aspectTimer?.invalidate() }

    func start() {
        guard window == nil, model.canPictureInPicture, model.mpv.rendererReady,
              let mainWindow, let container = findContainer(mainWindow.contentView) else { return }
        self.container = container
        let panel = FloatingVideoPanel(contentRect: NSRect(x: 0, y: 0, width: 400, height: 225),
                                       styleMask: [.borderless, .resizable, .nonactivatingPanel], backing: .buffered, defer: false)
        panel.title = "Picture in Picture"
        panel.isReleasedWhenClosed = false; panel.delegate = self
        panel.level = .floating; panel.isFloatingPanel = true; panel.hidesOnDeactivate = false
        panel.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary]
        panel.backgroundColor = .clear; panel.isOpaque = false; panel.hasShadow = true
        panel.appearance = PlayerPreferences.shared.nativeAppearance
        panel.isMovableByWindowBackground = true
        panel.acceptsMouseMovedEvents = true
        panel.onMoveEnded = { [weak self] in self?.finishMoving() }
        panel.onResizeEnded = { [weak self] in self?.savePlacement() }
        let video = container.video
        originalFullscreen = video.onFullscreen
        video.onFullscreen = { [weak self] in self?.stop() }
        video.dragWindowOnMouseDown = true
        container.onDismantle = { [weak self] in self?.stop(activateMain: false) }
        panel.contentView = FloatingVideoContent(video: video, model: model, onReturn: { [weak self] in self?.stop() })
        window = panel
        let saved = PlayerPreferences.shared.pictureInPicturePlacement
        let screen = saved.flatMap { saved in NSScreen.screens.first { PictureInPicturePlacement.displayID($0) == saved.displayID } }
            ?? mainWindow.screen ?? NSScreen.main
        let visible = screen?.visibleFrame ?? mainWindow.frame
        panel.setFrameOrigin(visible.origin)
        updateAspectRatio()
        if let saved {
            panel.setFrame(saved.frame(on: visible, ratio: panel.contentAspectRatio.width,
                                       minimum: panel.contentMinSize.width, maximum: panel.contentMaxSize.width), display: false)
        } else {
            panel.setFrameOrigin(NSPoint(x: visible.maxX - panel.frame.width - 20, y: visible.maxY - panel.frame.height - 20))
        }
        model.isPictureInPicture = true
        let timer = Timer(timeInterval: 0.5, repeats: true) { [weak self] _ in self?.updateAspectRatio() }
        aspectTimer = timer; RunLoop.main.add(timer, forMode: .common)
        if !hiddenTest {
            panel.orderFrontRegardless()
            hidMainWindow = mainWindow.isVisible
            mainWindow.orderOut(nil)
        }
        video.openGLContext?.update(); video.needsDisplay = true
    }

    func stop(activateMain: Bool = true, restoreMain: Bool = true) {
        guard let panel = window else { return }
        savePlacement()
        PictureInPictureBackgroundCursor.restore()
        (panel.contentView as? FloatingVideoContent)?.stopUpdatingSubtitles()
        window = nil
        aspectTimer?.invalidate(); aspectTimer = nil
        if let container {
            container.video.dragWindowOnMouseDown = false
            container.video.onFullscreen = originalFullscreen
            container.onDismantle = nil
            container.attachVideo()
        }
        panel.orderOut(nil); panel.close()
        container = nil; originalFullscreen = nil
        model.isPictureInPicture = false
        if restoreMain && !hiddenTest {
            if activateMain {
                mainWindow?.deminiaturize(nil)
                mainWindow?.makeKeyAndOrderFront(nil)
                NSApp.activate(ignoringOtherApps: true)
            } else if hidMainWindow {
                mainWindow?.orderFront(nil)
            }
        }
        hidMainWindow = false
    }

    private func updateAspectRatio() {
        guard let panel = window else { return }
        let width = model.mpv.number("video-out-params/dw") ?? model.mpv.number("video-params/w") ?? 16
        let height = model.mpv.number("video-out-params/dh") ?? model.mpv.number("video-params/h") ?? 9
        let ratio = min(4, max(0.25, width / max(1, height)))
        let screen = panel.screen?.visibleFrame ?? mainWindow?.screen?.visibleFrame ?? NSRect(x: 0, y: 0, width: 1280, height: 800)
        let maxHeight = min(600, screen.height * 0.8), maxWidth = min(900, screen.width * 0.8)
        let availableWidth = min(maxWidth, maxHeight * ratio)
        let minWidth = min(availableWidth, max(240, 156 * ratio))
        panel.contentMinSize = NSSize(width: minWidth, height: minWidth / ratio)
        panel.contentMaxSize = NSSize(width: availableWidth, height: availableWidth / ratio)
        let changedAspect = abs(panel.contentAspectRatio.width / max(1, panel.contentAspectRatio.height) - ratio) > 0.001
        guard changedAspect || panel.frame.width < minWidth || panel.frame.width > availableWidth else { return }
        let placement = PictureInPicturePlacement(frame: panel.frame, screen: screen, displayID: 0)
        panel.contentAspectRatio = NSSize(width: ratio, height: 1)
        panel.setFrame(placement.frame(on: screen, ratio: ratio, minimum: minWidth, maximum: availableWidth), display: true)
    }

    func finishMoving() {
        guard let panel = window, let screen = panel.screen else { return }
        updateAspectRatio()
        panel.setFrame(PictureInPicturePlacement.snapped(panel.frame, to: screen.visibleFrame), display: true)
        savePlacement()
    }

    private func savePlacement() {
        guard let panel = window, let screen = panel.screen else { return }
        PlayerPreferences.shared.pictureInPicturePlacement = PictureInPicturePlacement(
            frame: panel.frame, screen: screen.visibleFrame, displayID: PictureInPicturePlacement.displayID(screen))
    }

    func windowDidEndLiveResize(_ notification: Notification) { savePlacement() }

    func windowShouldClose(_ sender: NSWindow) -> Bool { stop(); return false }

    private func findContainer(_ view: NSView?) -> VideoContainer? {
        if let container = view as? VideoContainer { return container }
        for child in view?.subviews ?? [] { if let container = findContainer(child) { return container } }
        return nil
    }
}

private final class FloatingVideoPanel: NSPanel {
    var onMoveEnded: (() -> Void)?
    var onResizeEnded: (() -> Void)?
    override func performDrag(with event: NSEvent) {
        super.performDrag(with: event)
        onMoveEnded?()
    }
    override var canBecomeKey: Bool { true }
    override var canBecomeMain: Bool { false }
    override func performClose(_ sender: Any?) {
        if delegate?.windowShouldClose?(self) ?? true { close() }
    }
}

private final class FloatingVideoContent: NSView {
    private let model: PlayerModel
    private let overlay: FloatingVideoOverlay
    private let visibility = HUDVisibility(scheduler: RunLoopScheduler.shared)
    private var tracking: NSTrackingArea?
    private var hovering = false
    private var interacting = false
    private var updatesSubtitles = true
    init(video: VideoView, model: PlayerModel, onReturn: @escaping () -> Void) {
        self.model = model
        overlay = FloatingVideoOverlay(rootView: FloatingVideoControls(model: model, visibility: visibility, onReturn: onReturn))
        super.init(frame: NSRect(x: 0, y: 0, width: 400, height: 225))
        visibility.onChange = { [weak self] progress in
            guard let self else { return }
            self.overlay.alphaValue = progress
            self.updateSubtitleClearance()
        }
        overlay.rootView.onInteractionChanged = { [weak self] editing in
            guard let self else { return }
            self.interacting = editing
            self.setControlsVisible(editing || self.hovering)
        }
        wantsLayer = true; layer?.backgroundColor = NSColor.black.cgColor
        layer?.cornerRadius = 10; layer?.masksToBounds = true
        video.removeFromSuperview(); video.frame = bounds; video.autoresizingMask = [.width, .height]
        addSubview(video)
        overlay.frame = bounds; overlay.autoresizingMask = [.width, .height]; overlay.alphaValue = 0; addSubview(overlay)
        // Feedback for keyboard actions must not depend on the controls being revealed.
        let indicator = FloatingVideoIndicatorHost(rootView: FloatingVideoIndicator(model: model))
        indicator.frame = bounds; indicator.autoresizingMask = [.width, .height]; addSubview(indicator)
        let resize = FloatingVideoResizeView(frame: bounds)
        resize.autoresizingMask = [.width, .height]; addSubview(resize)
        updateSubtitleClearance()
        setControlsVisible(true)
        DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [weak self] in
            guard let self, !self.hovering, !self.interacting else { return }; self.setControlsVisible(false)
        }
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is not supported") }
    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let tracking { removeTrackingArea(tracking) }
        let area = NSTrackingArea(rect: .zero, options: [.inVisibleRect, .activeAlways, .mouseEnteredAndExited], owner: self)
        addTrackingArea(area); tracking = area
    }
    override func mouseEntered(with event: NSEvent) { hovering = true; setControlsVisible(true) }
    override func mouseExited(with event: NSEvent) { hovering = false; if !interacting { setControlsVisible(false) } }
    override func setFrameSize(_ newSize: NSSize) {
        super.setFrameSize(newSize)
        updateSubtitleClearance()
    }
    private func setControlsVisible(_ visible: Bool) {
        visibility.setVisible(visible)
    }
    private func updateSubtitleClearance() {
        guard updatesSubtitles else { return }
        model.setPictureInPictureSubtitleClearance(height: bounds.height, visibility: visibility.progress,
                                                  controlsHeight: FloatingVideoOverlay.bottomControlsHeight)
    }
    func stopUpdatingSubtitles() {
        updatesSubtitles = false
        visibility.setVisible(false, animated: false)
    }
}

/// Keep generous resize targets above the video, whose mouse handler moves the window.
private final class FloatingVideoResizeView: NSView {
    private struct Edge: OptionSet {
        let rawValue: Int
        static let left = Edge(rawValue: 1), right = Edge(rawValue: 2)
        static let bottom = Edge(rawValue: 4), top = Edge(rawValue: 8)
    }
    private var drag: (edge: Edge, frame: NSRect, point: NSPoint)?
    private var tracking: NSTrackingArea?
    private static let descendingCursor = diagonalCursor("arrow.up.left.and.arrow.down.right")
    private static let ascendingCursor = diagonalCursor("arrow.up.right.and.arrow.down.left")

    override init(frame: NSRect) {
        super.init(frame: frame)
        identifier = NSUserInterfaceItemIdentifier("pip.resize")
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is not supported") }
    override var mouseDownCanMoveWindow: Bool { false }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    private var regions: [(NSRect, Edge)] {
        let w = bounds.width, h = bounds.height
        let edge: CGFloat = 10, corner: CGFloat = 22
        return [
            (NSRect(x: 0, y: 0, width: corner, height: corner), [.left, .bottom]),
            (NSRect(x: w - corner, y: 0, width: corner, height: corner), [.right, .bottom]),
            (NSRect(x: 0, y: h - corner, width: corner, height: corner), [.left, .top]),
            (NSRect(x: w - corner, y: h - corner, width: corner, height: corner), [.right, .top]),
            (NSRect(x: 0, y: corner, width: edge, height: h - 2 * corner), .left),
            (NSRect(x: w - edge, y: corner, width: edge, height: h - 2 * corner), .right),
            (NSRect(x: corner, y: 0, width: w - 2 * corner, height: edge), .bottom),
            (NSRect(x: corner, y: h - edge, width: w - 2 * corner, height: edge), .top)
        ]
    }

    override func hitTest(_ point: NSPoint) -> NSView? {
        let local = convert(point, from: superview)
        return regions.contains(where: { $0.0.contains(local) }) ? self : nil
    }

    override func resetCursorRects() {
        for (rect, edge) in regions {
            addCursorRect(rect, cursor: cursor(for: edge))
        }
    }

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let tracking { removeTrackingArea(tracking) }
        // Cursor rects alone only work in the key window. PiP must also resize over other apps.
        let area = NSTrackingArea(rect: .zero,
                                  options: [.inVisibleRect, .activeAlways, .mouseEnteredAndExited, .mouseMoved, .enabledDuringMouseDrag],
                                  owner: self)
        addTrackingArea(area); tracking = area
    }

    override func mouseEntered(with event: NSEvent) { updateCursor(with: event) }
    override func mouseMoved(with event: NSEvent) { updateCursor(with: event) }
    override func mouseExited(with event: NSEvent) {
        if drag == nil {
            NSCursor.arrow.set()
            PictureInPictureBackgroundCursor.restore()
        }
    }

    override func viewWillMove(toWindow newWindow: NSWindow?) {
        if newWindow == nil { PictureInPictureBackgroundCursor.restore() }
        super.viewWillMove(toWindow: newWindow)
    }

    private func updateCursor(with event: NSEvent) {
        let point = convert(event.locationInWindow, from: nil)
        let edge = drag?.edge ?? regions.first(where: { $0.0.contains(point) })?.1
        if edge != nil { PictureInPictureBackgroundCursor.enable() }
        (edge.map { cursor(for: $0) } ?? .arrow).set()
        if edge == nil { PictureInPictureBackgroundCursor.restore() }
    }

    private func cursor(for edge: Edge) -> NSCursor {
        if #available(macOS 15.0, *) {
            let position: NSCursor.FrameResizePosition
            switch edge {
            case [.left, .top]: position = .topLeft
            case [.right, .top]: position = .topRight
            case [.left, .bottom]: position = .bottomLeft
            case [.right, .bottom]: position = .bottomRight
            case .left: position = .left
            case .right: position = .right
            case .top: position = .top
            default: position = .bottom
            }
            return .frameResize(position: position, directions: .all)
        }
        let horizontal = edge.contains(.left) || edge.contains(.right)
        let vertical = edge.contains(.top) || edge.contains(.bottom)
        if horizontal && vertical {
            return edge == [.left, .top] || edge == [.right, .bottom] ? Self.descendingCursor : Self.ascendingCursor
        }
        return horizontal ? .resizeLeftRight : .resizeUpDown
    }

    private static func diagonalCursor(_ symbol: String) -> NSCursor {
        guard let image = NSImage(systemSymbolName: symbol, accessibilityDescription: nil) else { return .crosshair }
        return NSCursor(image: image, hotSpot: NSPoint(x: image.size.width / 2, y: image.size.height / 2))
    }

    override func mouseDown(with event: NSEvent) {
        guard let window,
              let region = regions.first(where: { $0.0.contains(convert(event.locationInWindow, from: nil)) }) else { return }
        drag = (region.1, window.frame, window.convertPoint(toScreen: event.locationInWindow))
        PictureInPictureBackgroundCursor.enable()
        cursor(for: region.1).set()
    }

    override func mouseDragged(with event: NSEvent) {
        guard let window, let drag else { return }
        let point = window.convertPoint(toScreen: event.locationInWindow)
        let dx = point.x - drag.point.x, dy = point.y - drag.point.y
        let horizontal = drag.edge.contains(.left) || drag.edge.contains(.right)
        let vertical = drag.edge.contains(.top) || drag.edge.contains(.bottom)
        let ratio = window.contentAspectRatio.width / window.contentAspectRatio.height
        let widthDelta = drag.edge.contains(.left) ? -dx : dx
        let heightDelta = drag.edge.contains(.bottom) ? -dy : dy
        // Project corner drags onto the aspect-ratio diagonal, so either axis feels responsive.
        let delta = horizontal && vertical ? (widthDelta * ratio + heightDelta) / (ratio * ratio + 1) * ratio
            : horizontal ? widthDelta : heightDelta * ratio
        let width = min(window.contentMaxSize.width, max(window.contentMinSize.width, drag.frame.width + delta))
        let height = width / ratio
        let x = drag.edge.contains(.left) ? drag.frame.maxX - width
            : horizontal ? drag.frame.minX : drag.frame.midX - width / 2
        let y = drag.edge.contains(.bottom) ? drag.frame.maxY - height
            : vertical ? drag.frame.minY : drag.frame.midY - height / 2
        window.setFrame(NSRect(x: x, y: y, width: width, height: height), display: true)
        cursor(for: drag.edge).set()
    }

    override func mouseUp(with event: NSEvent) {
        drag = nil; updateCursor(with: event)
        (window as? FloatingVideoPanel)?.onResizeEnded?()
    }

    override func draw(_ dirtyRect: NSRect) {
        // A small, always-visible grip makes resizing discoverable even with controls hidden.
        let shadow = NSShadow()
        shadow.shadowColor = NSColor.black.withAlphaComponent(0.8)
        shadow.shadowBlurRadius = 2
        NSGraphicsContext.saveGraphicsState(); shadow.set()
        NSColor.white.withAlphaComponent(0.65).setStroke()
        let path = NSBezierPath(); path.lineWidth = 1.5; path.lineCapStyle = .round
        for length: CGFloat in [4, 8, 12] {
            path.move(to: NSPoint(x: bounds.maxX - 6 - length, y: 6))
            path.line(to: NSPoint(x: bounds.maxX - 6, y: 6 + length))
        }
        path.stroke(); NSGraphicsContext.restoreGraphicsState()
    }
}

private final class FloatingVideoOverlay: NSHostingView<FloatingVideoControls> {
    static let bottomControlsHeight: CGFloat = 72
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
    override func hitTest(_ point: NSPoint) -> NSView? {
        let local = convert(point, from: superview)
        let fromBottom = isFlipped ? bounds.height - local.y : local.y
        guard rootView.visibility.isVisible, alphaValue > 0,
              fromBottom < Self.bottomControlsHeight || fromBottom > bounds.height - 48 else { return nil }
        return super.hitTest(point)
    }
}

private final class FloatingVideoIndicatorHost: NSHostingView<FloatingVideoIndicator> {
    override func hitTest(_ point: NSPoint) -> NSView? { nil }
}

/// The player's brief on-screen indicator, sized for the floating window.
private struct FloatingVideoIndicator: View {
    let model: PlayerModel
    // Follow only the indicator: observing the model would redraw on every playback sample.
    private let indicator = State<PlaybackIndicator?>(initialValue: nil)
    init(model: PlayerModel) { self.model = model }
    var body: some View {
        ZStack(alignment: .topLeading) {
            Color.clear
            if let indicator = indicator.wrappedValue {
                VStack(alignment: .leading, spacing: 2) {
                    Label(indicator.text, systemImage: indicator.symbol)
                        .font(.system(size: 12, weight: .semibold)).monospacedDigit().lineLimit(1)
                    if let detail = indicator.chapterName {
                        Text(detail).font(.system(size: 10, weight: .medium)).opacity(0.75).lineLimit(1)
                    }
                }
                .foregroundStyle(.white)
                .padding(.horizontal, 10).padding(.vertical, 7)
                .background(.black.opacity(0.75), in: RoundedRectangle(cornerRadius: 8))
                .padding(.leading, 10).padding(.top, 48)
                .accessibilityElement(children: .combine)
            }
        }
        .onChange(of: model.indicator?.text, initial: true) { indicator.wrappedValue = model.indicator }
    }
}

private struct FloatingVideoControls: View {
    @Bindable var model: PlayerModel
    let visibility: HUDVisibility
    @ObservedObject var preferences = PlayerPreferences.shared
    private let focusedControl = FocusState<String?>()
    let onReturn: () -> Void
    var onInteractionChanged: (Bool) -> Void = { _ in }
    var body: some View {
        PlaybackProgressReader(progress: model.playbackProgress, enabled: visibility.isVisible || visibility.isAnimating) {
            controlsContent
        }
    }
    private var controlsContent: some View {
        VStack(spacing: 0) {
            HStack(spacing: 8) {
                button("xmark", label: "Close picture in picture", action: onReturn)
                Spacer(minLength: 0)
                if let segment = model.skippableSegment {
                    EpisodeSkipButton(model: model, kind: segment)
                } else {
                    Text(model.media?.deletingPathExtension().lastPathComponent ?? "Player")
                    .font(.system(size: 11, weight: .medium)).lineLimit(1)
                    .padding(.horizontal, 10).padding(.vertical, 5)
                    .background(preferences.surface.opacity(0.92), in: Capsule())
                }
                Spacer(minLength: 0)
                button("pip.exit", label: "Return to player", action: onReturn)
            }.padding(.horizontal, 24).padding(.vertical, 10)
                .background(LinearGradient(colors: [preferences.surface.opacity(0.65), .clear], startPoint: .top, endPoint: .bottom))
                .offset(y: -(1 - visibility.progress) * 8)
            Spacer(minLength: 0)
            VStack(spacing: 4) {
                HStack(spacing: 8) {
                    PlaybackSlider(value: model.position, duration: model.duration, media: nil,
                                   previewsEnabled: false, accent: preferences.accentColor, progressHeight: 3, controlSize: .mini,
                                   bookmarks: model.bookmarkList.items, intro: model.playbackIntro, outro: model.playbackOutro,
                                   onChange: { model.scrub(to: $0) },
                                   onEditingChanged: { model.setScrubbing($0); onInteractionChanged($0) })
                        .frame(height: 20).disabled(model.duration <= 0)
                    Text("−" + clockTime(max(0, model.duration - model.position)))
                        .font(.system(size: 10)).monospacedDigit().fixedSize()
                        .foregroundStyle(preferences.currentPalette.secondary)
                        .accessibilityLabel("Time remaining").help("Time remaining")
                }
                HStack(spacing: 4) {
                    button("gobackward.10", label: "Back 10 seconds") { model.skip(-10) }
                    button(model.paused ? "play.fill" : "pause.fill", label: model.paused ? "Play" : "Pause", prominent: true) { model.togglePause() }
                    button("goforward.10", label: "Forward 10 seconds") { model.skip(10) }
                    Spacer(minLength: 4)
                    button(model.volume == 0 ? "speaker.slash.fill" : "speaker.wave.2.fill", label: model.volume == 0 ? "Unmute" : "Mute") { model.toggleMute() }
                    PlayerSlider(value: $model.volume, range: 0...100, accent: preferences.accentColor, label: "Volume", onEditingChanged: onInteractionChanged)
                        .frame(minWidth: 36, maxWidth: 72).frame(height: 20)
                }
            }.padding(.horizontal, 10).padding(.vertical, 6)
                .background(preferences.surface.opacity(0.96), in: RoundedRectangle(cornerRadius: 10))
                .overlay(RoundedRectangle(cornerRadius: 10).stroke(preferences.accentColor.opacity(0.22), lineWidth: 1).allowsHitTesting(false))
                .shadow(color: .black.opacity(0.22), radius: 8, y: 2)
                .padding(.horizontal, 14).padding(.bottom, 8)
                .offset(y: (1 - visibility.progress) * 8)
        }.foregroundStyle(preferences.currentPalette.foreground).tint(preferences.accentColor).preferredColorScheme(preferences.colorScheme)
            .accessibilityHidden(!visibility.isVisible)
            .onDisappear { if model.isSeeking { model.setScrubbing(false) } }
    }
    private func button(_ symbol: String, label: String, prominent: Bool = false, action: @escaping () -> Void) -> some View {
        Button(action: action) { Image(systemName: symbol).font(.system(size: 15, weight: .medium)).frame(width: 28, height: 28).contentShape(Rectangle()) }
            .buttonStyle(PictureInPictureButtonStyle(prominent: prominent))
            .focused(focusedControl.projectedValue, equals: label).focusEffectDisabled()
            .overlay(RoundedRectangle(cornerRadius: 8).stroke(focusedControl.wrappedValue == label ? preferences.accentColor : .clear, lineWidth: 1.5).allowsHitTesting(false))
            .help(label).accessibilityLabel(label)
    }
}

private struct PictureInPictureButtonStyle: ButtonStyle {
    var prominent: Bool
    @ObservedObject var preferences = PlayerPreferences.shared
    private let hovering = State(initialValue: false)

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .foregroundStyle(prominent ? preferences.accentForeground : preferences.currentPalette.foreground)
            .background(prominent ? preferences.accentColor : preferences.surface.opacity(0.92), in: RoundedRectangle(cornerRadius: 8))
            .overlay(RoundedRectangle(cornerRadius: 8).fill(preferences.accentColor.opacity(!prominent && hovering.wrappedValue ? 0.16 : 0)).allowsHitTesting(false))
            .brightness(configuration.isPressed ? -0.1 : 0)
            .onHover { hovering.wrappedValue = $0 }
    }
}
