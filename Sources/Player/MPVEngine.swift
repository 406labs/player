import AppKit
import CMpv
import MPVBridge
import OpenGL.GL3
import PlayerCore
import PlayerEngine
import SwiftUI

/// mpv can notify from its worker threads. Keep at most one main-run-loop
/// delivery pending, clearing it before update() so concurrent updates survive.
final class RenderWakeup {
    private let lock = NSLock()
    private var pending = false
    private var callbacks = 0
    private var deliveries = 0
    var onUpdate: (() -> Void)?
    let coalesces: Bool
    init(coalesces: Bool = true) { self.coalesces = coalesces }
    var counts: (callbacks: Int, deliveries: Int) {
        lock.lock(); defer { lock.unlock() }
        return (callbacks, deliveries)
    }
    func schedule() {
        lock.lock()
        callbacks += 1
        if coalesces && pending { lock.unlock(); return }
        pending = true
        lock.unlock()
        RunLoop.main.perform(inModes: [.default, .eventTracking, .modalPanel]) { [weak self] in
            guard let self else { return }
            self.lock.lock()
            self.pending = false
            self.deliveries += 1
            self.lock.unlock()
            self.onUpdate?()
        }
        CFRunLoopWakeUp(CFRunLoopGetMain())
    }
}

final class VideoView: NSOpenGLView {
    private var renderer: OpaquePointer?
    private let engine: MPVEngine
    private let renderWakeup = RenderWakeup(coalesces: !(CommandLine.arguments.contains("--smoke-test")
        && CommandLine.arguments.contains("--energy-legacy-render")))
    private var emptyUpdates = 0
    var renderDiagnostics: [String: Int] {
        let counts = renderWakeup.counts
        return ["callbacks": counts.callbacks, "deliveries": counts.deliveries, "emptyUpdates": emptyUpdates]
    }
    var onError: ((String) -> Void)?
    var onFullscreen: (() -> Void)?
    var onFrameRendered: ((CGSize) -> Void)?
    var dragWindowOnMouseDown = false

    init?(engine: MPVEngine) {
        self.engine = engine
        let attributes: [NSOpenGLPixelFormatAttribute] = [
            UInt32(NSOpenGLPFAOpenGLProfile), UInt32(NSOpenGLProfileVersion3_2Core),
            UInt32(NSOpenGLPFADoubleBuffer), UInt32(NSOpenGLPFAAccelerated),
            UInt32(NSOpenGLPFAColorSize), 24, UInt32(NSOpenGLPFAAlphaSize), 8, 0
        ]
        super.init(frame: .zero, pixelFormat: NSOpenGLPixelFormat(attributes: attributes))
        wantsBestResolutionOpenGLSurface = true
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is not supported") }
    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        if window != nil { prepareOpenGL(); needsDisplay = true }
    }
    override func prepareOpenGL() {
        super.prepareOpenGL()
        guard renderer == nil else { return }
        openGLContext?.makeCurrentContext()
        var interval: GLint = 1
        openGLContext?.setValues(&interval, for: .swapInterval)
        var error: Int32 = 0
        renderer = player_create_renderer(engine.handle, &error)
        guard let renderer else { onError?("Video renderer: \(String(cString: mpv_error_string(error)))"); return }
        engine.rendererReady = true
        DispatchQueue.main.async { [weak engine] in engine?.onRendererReady?() }
        renderWakeup.onUpdate = { [weak self] in
            guard let self, let renderer = self.renderer else { return }
            if self.renderWakeup.coalesces {
                self.openGLContext?.makeCurrentContext()
                let flags = mpv_render_context_update(renderer)
                guard flags & UInt64(MPV_RENDER_UPDATE_FRAME.rawValue) != 0 else {
                    self.emptyUpdates += 1
                    return
                }
            }
            self.needsDisplay = true
        }
        mpv_render_context_set_update_callback(renderer, { context in
            guard let context else { return }
            Unmanaged<RenderWakeup>.fromOpaque(context).takeUnretainedValue().schedule()
        }, Unmanaged.passUnretained(renderWakeup).toOpaque())
    }
    override func draw(_ dirtyRect: NSRect) {
        guard let renderer else { return }
        openGLContext?.makeCurrentContext()
        let pixels = convertToBacking(bounds)
        player_render(renderer, Int32(pixels.width), Int32(pixels.height))
        if engine.validateFrames { engine.renderedFrames += 1 }
        if engine.validateFrames && !engine.renderedVideo {
            engine.renderedVideo = player_frame_has_content(Int32(pixels.width), Int32(pixels.height)) != 0
        }
        openGLContext?.flushBuffer()
        mpv_render_context_report_swap(renderer)
        onFrameRendered?(bounds.size)
    }
    override func reshape() { super.reshape(); needsDisplay = true }
    override func viewWillMove(toSuperview newSuperview: NSView?) {
        // PiP reparents this same renderer. Never carry a pane-resize transform
        // into the floating window.
        layer?.setAffineTransform(.identity)
        super.viewWillMove(toSuperview: newSuperview)
    }
    // In PiP the first click must start a drag even when the panel is not key.
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { dragWindowOnMouseDown || super.acceptsFirstMouse(for: event) }
    override func mouseDown(with event: NSEvent) {
        if event.clickCount == 2 { onFullscreen?() }
        else if dragWindowOnMouseDown { window?.performDrag(with: event) }
    }
    func shutdown() {
        guard let renderer else { return }
        mpv_render_context_set_update_callback(renderer, nil, nil)
        openGLContext?.makeCurrentContext()
        mpv_render_context_free(renderer)
        renderWakeup.onUpdate = nil
        withExtendedLifetime(renderWakeup) {}
        self.renderer = nil
        engine.rendererReady = false
    }
    deinit { shutdown() }
}

final class VideoContainer: NSView {
    let video: VideoView
    var onDismantle: (() -> Void)?
    private(set) var animatingResize = false
    private var videoAspect: CGFloat = 16 / 9
    var onViewportChanged: ((CGSize) -> Void)?
    init(video: VideoView) {
        self.video = video
        super.init(frame: .zero)
        wantsLayer = true
        layer?.masksToBounds = true
        attachVideo()
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is not supported") }
    func attachVideo() {
        animatingResize = false
        video.removeFromSuperview()
        video.frame = bounds; video.autoresizingMask = []
        addSubview(video)
        video.openGLContext?.update(); video.needsDisplay = true
    }

    func setAnimatingResize(_ active: Bool, aspect: () -> CGFloat) {
        guard active != animatingResize else { return }
        animatingResize = active
        if active { videoAspect = max(0.01, aspect()) }
        needsLayout = true
    }

    override func setFrameSize(_ newSize: NSSize) {
        super.setFrameSize(newSize)
        needsLayout = true
    }

    override func layout() {
        super.layout()
        guard video.superview === self else { return }
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        if animatingResize, let videoLayer = video.layer, video.bounds.width > 0, video.bounds.height > 0 {
            // Keep decoding into one backing surface during the transition.
            // Uniform scaling preserves the video's aspect ratio, including
            // when the viewport crosses from letterboxing to pillarboxing.
            let originalHeight = min(video.bounds.height, video.bounds.width / videoAspect)
            let fittedHeight = min(bounds.height, bounds.width / videoAspect)
            let scale = fittedHeight / originalHeight
            videoLayer.setAffineTransform(CGAffineTransform(scaleX: scale, y: scale))
            // AppKit backing layers use their own anchor point (often 0,0).
            // Center the scaled frame without changing that anchor.
            videoLayer.position = CGPoint(
                x: bounds.midX + (videoLayer.anchorPoint.x - 0.5) * video.bounds.width * scale,
                y: bounds.midY + (videoLayer.anchorPoint.y - 0.5) * video.bounds.height * scale)
        } else {
            video.layer?.setAffineTransform(.identity)
            if video.frame != bounds {
                video.frame = bounds
                video.openGLContext?.update()
                video.needsDisplay = true
            }
        }
        CATransaction.commit()
        onViewportChanged?(bounds.size)
    }
}

struct VideoSurface: NSViewRepresentable {
    let model: PlayerModel
    @ObservedObject var sidebar: HUDVisibility
    @ObservedObject var drawer: HUDVisibility
    @ObservedObject var clip: HUDVisibility
    @ObservedObject var episodes: HUDVisibility
    func makeNSView(context: Context) -> NSView {
        guard let view = VideoView(engine: model.engine) else {
            DispatchQueue.main.async { model.notice = "Could not create the video surface on this Mac." }
            return NSView()
        }
        view.onError = { [weak model] in model?.notice = $0 }
        view.onFullscreen = { NSApp.keyWindow?.toggleFullScreen(nil) }
        return VideoContainer(video: view)
    }
    func updateNSView(_ nsView: NSView, context: Context) {
        guard let container = nsView as? VideoContainer else { return }
        container.setAnimatingResize(sidebar.isAnimating || drawer.isAnimating || clip.isAnimating || episodes.isAnimating) {
            let width = model.engine.number("video-out-params/dw") ?? 16
            let height = model.engine.number("video-out-params/dh") ?? 9
            return CGFloat(width / max(1, height))
        }
    }
    func sizeThatFits(_ proposal: ProposedViewSize, nsView: NSView, context: Context) -> CGSize? {
        // The video fills the available viewport. Its temporarily retained GL
        // backing size must not become the window's minimum during pane reveals.
        CGSize(width: proposal.width ?? 0, height: proposal.height ?? 0)
    }
    static func dismantleNSView(_ nsView: NSView, coordinator: ()) {
        guard let container = nsView as? VideoContainer else { return }
        container.onDismantle?()
        container.video.shutdown()
    }
}
