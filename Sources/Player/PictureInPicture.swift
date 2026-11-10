import AppKit
import Combine
import SwiftUI

/// Move the existing renderer between windows; never create a second mpv session.
final class PictureInPictureController: NSObject, NSWindowDelegate {
    private let model: PlayerModel
    private weak var mainWindow: NSWindow?
    private weak var container: VideoContainer?
    private var originalFullscreen: (() -> Void)?
    private var subscription: AnyCancellable?
    private var aspectTimer: Timer?
    private(set) var window: NSPanel?
    var video: VideoView? { container?.video }
    private var hiddenTest: Bool { CommandLine.arguments.contains("--headless") }

    init(model: PlayerModel, window: NSWindow) {
        self.model = model; mainWindow = window
        super.init()
        subscription = model.$tracks.combineLatest(model.$media).receive(on: RunLoop.main).sink { [weak self] tracks, media in
            guard let self, self.window != nil else { return }
            if media == nil || (!tracks.isEmpty && !tracks.contains(where: { $0.kind == "video" })) {
                self.stop(activateMain: false)
            } else if !tracks.isEmpty { self.updateAspectRatio() }
        }
    }
    deinit { aspectTimer?.invalidate() }

    func start() {
        guard window == nil, model.canPictureInPicture, model.engine.rendererReady,
              let mainWindow, let container = findContainer(mainWindow.contentView) else { return }
        self.container = container
        let panel = FloatingVideoPanel(contentRect: NSRect(x: 0, y: 0, width: 400, height: 225),
                                       styleMask: [.borderless, .resizable, .nonactivatingPanel], backing: .buffered, defer: false)
        panel.title = "Picture in Picture"
        panel.isReleasedWhenClosed = false; panel.delegate = self
        panel.level = .floating; panel.isFloatingPanel = true; panel.hidesOnDeactivate = false
        panel.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary]
        panel.backgroundColor = .clear; panel.isOpaque = false; panel.hasShadow = true
        panel.isMovableByWindowBackground = true
        let video = container.video
        originalFullscreen = video.onFullscreen
        video.onFullscreen = { [weak self] in self?.stop() }
        video.dragWindowOnMouseDown = true
        container.onDismantle = { [weak self] in self?.stop(activateMain: false) }
        panel.contentView = FloatingVideoContent(video: video, model: model, onReturn: { [weak self] in self?.stop() })
        window = panel
        updateAspectRatio()
        let screen = mainWindow.screen?.visibleFrame ?? NSScreen.main?.visibleFrame ?? mainWindow.frame
        panel.setFrameOrigin(NSPoint(x: screen.maxX - panel.frame.width - 20, y: screen.maxY - panel.frame.height - 20))
        model.isPictureInPicture = true
        let timer = Timer(timeInterval: 0.5, repeats: true) { [weak self] _ in self?.updateAspectRatio() }
        aspectTimer = timer; RunLoop.main.add(timer, forMode: .common)
        if !hiddenTest { panel.orderFrontRegardless() }
        video.openGLContext?.update(); video.needsDisplay = true
    }

    func stop(activateMain: Bool = true) {
        guard let panel = window else { return }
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
        if activateMain && !hiddenTest {
            mainWindow?.deminiaturize(nil)
            mainWindow?.makeKeyAndOrderFront(nil)
            NSApp.activate(ignoringOtherApps: true)
        }
    }

    private func updateAspectRatio() {
        guard let panel = window else { return }
        let width = model.engine.number("video-out-params/dw") ?? model.engine.number("video-params/w") ?? 16
        let height = model.engine.number("video-out-params/dh") ?? model.engine.number("video-params/h") ?? 9
        let ratio = min(4, max(0.25, width / max(1, height)))
        let screen = panel.screen?.visibleFrame ?? mainWindow?.screen?.visibleFrame ?? NSRect(x: 0, y: 0, width: 1280, height: 800)
        let maxHeight = min(600, screen.height * 0.8), maxWidth = min(900, screen.width * 0.8)
        let availableWidth = min(maxWidth, maxHeight * ratio)
        let minWidth = min(availableWidth, max(ratio < 1 ? 180 : 240, 100 * ratio))
        panel.contentMinSize = NSSize(width: minWidth, height: minWidth / ratio)
        panel.contentMaxSize = NSSize(width: availableWidth, height: availableWidth / ratio)
        guard abs(panel.contentAspectRatio.width / max(1, panel.contentAspectRatio.height) - ratio) > 0.001 else { return }
        panel.contentAspectRatio = NSSize(width: ratio, height: 1)
        let newWidth = min(panel.contentMaxSize.width, max(panel.contentMinSize.width, min(panel.frame.width, 320 * ratio)))
        panel.setContentSize(NSSize(width: newWidth, height: newWidth / ratio))
    }

    func windowShouldClose(_ sender: NSWindow) -> Bool { stop(); return false }

    private func findContainer(_ view: NSView?) -> VideoContainer? {
        if let container = view as? VideoContainer { return container }
        for child in view?.subviews ?? [] { if let container = findContainer(child) { return container } }
        return nil
    }
}

private final class FloatingVideoPanel: NSPanel {
    override var canBecomeKey: Bool { true }
    override var canBecomeMain: Bool { false }
    override func performClose(_ sender: Any?) {
        if delegate?.windowShouldClose?(self) ?? true { close() }
    }
}

private final class FloatingVideoContent: NSView {
    private let overlay: FloatingVideoOverlay
    private var tracking: NSTrackingArea?
    private var hovering = false
    init(video: VideoView, model: PlayerModel, onReturn: @escaping () -> Void) {
        overlay = FloatingVideoOverlay(rootView: FloatingVideoControls(model: model, onReturn: onReturn))
        super.init(frame: NSRect(x: 0, y: 0, width: 400, height: 225))
        wantsLayer = true; layer?.backgroundColor = NSColor.black.cgColor
        layer?.cornerRadius = 10; layer?.masksToBounds = true
        video.removeFromSuperview(); video.frame = bounds; video.autoresizingMask = [.width, .height]
        addSubview(video)
        overlay.frame = bounds; overlay.autoresizingMask = [.width, .height]; addSubview(overlay)
        DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [weak self] in
            guard let self, !self.hovering else { return }; self.overlay.alphaValue = 0
        }
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is not supported") }
    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let tracking { removeTrackingArea(tracking) }
        let area = NSTrackingArea(rect: .zero, options: [.inVisibleRect, .activeAlways, .mouseEnteredAndExited], owner: self)
        addTrackingArea(area); tracking = area
    }
    override func mouseEntered(with event: NSEvent) { hovering = true; overlay.alphaValue = 1 }
    override func mouseExited(with event: NSEvent) { hovering = false; overlay.alphaValue = 0 }
}

private final class FloatingVideoOverlay: NSHostingView<FloatingVideoControls> {
    override func hitTest(_ point: NSPoint) -> NSView? {
        let local = convert(point, from: superview)
        guard alphaValue > 0, local.y < 48 || local.y > bounds.height - 48 else { return nil }
        return super.hitTest(point)
    }
}

private struct FloatingVideoControls: View {
    @ObservedObject var model: PlayerModel
    let onReturn: () -> Void
    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 8) {
                button("xmark", label: "Close picture in picture", action: onReturn)
                Spacer(minLength: 0)
                Text(model.media?.deletingPathExtension().lastPathComponent ?? "Player")
                    .font(.system(size: 11, weight: .medium)).lineLimit(1)
                Spacer(minLength: 0)
                button("pip.exit", label: "Return to player", action: onReturn)
            }.padding(8).background(LinearGradient(colors: [.black.opacity(0.8), .clear], startPoint: .top, endPoint: .bottom))
            Spacer(minLength: 0)
            HStack(spacing: 18) {
                button("gobackward.10", label: "Back 10 seconds") { model.skip(-10) }
                button(model.paused ? "play.fill" : "pause.fill", label: model.paused ? "Play" : "Pause") { model.togglePause() }
                button("goforward.10", label: "Forward 10 seconds") { model.skip(10) }
            }.frame(maxWidth: .infinity).padding(10)
                .background(LinearGradient(colors: [.clear, .black.opacity(0.8)], startPoint: .top, endPoint: .bottom))
        }.foregroundStyle(.white).preferredColorScheme(.dark)
    }
    private func button(_ symbol: String, label: String, action: @escaping () -> Void) -> some View {
        Button(action: action) { Image(systemName: symbol).font(.system(size: 15, weight: .medium)).frame(width: 28, height: 28).contentShape(Rectangle()) }
            .buttonStyle(.plain).help(label).accessibilityLabel(label)
    }
}
