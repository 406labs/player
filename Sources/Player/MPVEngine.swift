import AppKit
import CMpv
import MPVBridge
import OpenGL.GL3
import SwiftUI

final class MPVEngine {
    struct PlaybackState {
        var paused = true
        var seeking = false
        var atEnd = false
        var duration: Double?
    }
    let handle: OpaquePointer
    private(set) var playbackState = PlaybackState()
    private(set) var playbackStateQueryCount = 0
    private(set) var positionQueryCount = 0
    var onFileLoaded: (() -> Void)?
    var onEnd: ((Bool, String?) -> Void)?
    var onTracksChanged: (() -> Void)?
    var onPlaybackStateChanged: (() -> Void)?
    var onRendererReady: (() -> Void)?
    private let eventWakeup = MPVEventWakeup()
    private(set) var eventDrainCount = 0
    var validateFrames = false
    var renderedVideo = false
    var renderedFrames = 0
    var rendererReady = false

    init() throws {
        guard let handle = mpv_create() else { throw PlayerError.message("Could not create the playback engine.") }
        self.handle = handle
        for (key, value) in ["vo": "libmpv", "hwdec": "auto-safe", "idle": "yes", "keep-open": "yes",
                             "terminal": "no", "input-default-bindings": "no", "input-vo-keyboard": "no",
                             "osc": "no", "config": "no", "ytdl": "no", "load-scripts": "no",
                             "sub-auto": "fuzzy", "osd-level": "0", "audio-display": "no",
                             "video-timing-offset": "0"] {
            mpv_set_option_string(handle, key, value)
        }
        let status = mpv_initialize(handle)
        guard status >= 0 else {
            mpv_terminate_destroy(handle)
            throw PlayerError.message(String(cString: mpv_error_string(status)))
        }
        mpv_observe_property(handle, 1, "track-list", MPV_FORMAT_NONE)
        for (index, property) in ["pause", "seeking", "eof-reached", "duration"].enumerated() {
            mpv_observe_property(handle, UInt64(index + 2), property,
                                 property == "duration" ? MPV_FORMAT_DOUBLE : MPV_FORMAT_FLAG)
        }
        mpv_request_log_messages(handle, "warn")
        eventWakeup.onWakeup = { [weak self] in self?.poll() }
        mpv_set_wakeup_callback(handle, { context in
            guard let context else { return }
            Unmanaged<MPVEventWakeup>.fromOpaque(context).takeUnretainedValue().schedule()
        }, Unmanaged.passUnretained(eventWakeup).toOpaque())
        eventWakeup.schedule()
    }

    deinit {
        mpv_set_wakeup_callback(handle, nil, nil)
        mpv_terminate_destroy(handle)
        // The callback's userdata must outlive mpv's worker threads.
        withExtendedLifetime(eventWakeup) {}
    }

    @discardableResult func command(_ arguments: [String]) -> Int32 {
        let allocated = arguments.map { strdup($0) }
        defer { allocated.forEach { free($0) } }
        var pointers = allocated.map { UnsafePointer<CChar>($0) }; pointers.append(nil)
        let result = pointers.withUnsafeMutableBufferPointer { mpv_command(handle, $0.baseAddress) }
        if result >= 0 {
            switch arguments.first {
            case "seek":
                // A seek can follow EOF before queued property events arrive.
                playbackState.atEnd = false; playbackState.seeking = true
            case "loadfile", "stop":
                playbackState.duration = nil; playbackState.atEnd = false; playbackState.seeking = false
            default: break
            }
        }
        return result
    }
    func applyRenderingQuality(_ quality: VideoRenderingProfile) {
        for (key, value) in quality.mpvOptions { set(key, value) }
    }

    func set(_ key: String, _ value: String) {
        let result = mpv_set_property_string(handle, key, value)
        // User actions may sample immediately, before the change event drains.
        if result >= 0, key == "pause" {
            if value == "yes" { playbackState.paused = true }
            else if value == "no" { playbackState.paused = false }
        }
    }
    /// Animation-driven properties must not wait for the playback thread.
    func setAsync(_ key: String, _ value: String) {
        value.withCString { string in
            var pointer: UnsafePointer<CChar>? = string
            _ = mpv_set_property_async(handle, 0, key, MPV_FORMAT_STRING, &pointer)
        }
    }
    func number(_ key: String) -> Double? {
        if key == "duration" { playbackStateQueryCount += 1 }
        if key == "time-pos" { positionQueryCount += 1 }
        var value = Double(0)
        return mpv_get_property(handle, key, MPV_FORMAT_DOUBLE, &value) >= 0 ? value : nil
    }
    var path: String? { string("path") }
    func string(_ property: String) -> String? {
        guard let value = mpv_get_property_string(handle, property) else { return nil }
        defer { mpv_free(value) }
        return String(cString: value)
    }
    func flag(_ key: String) -> Bool {
        if key == "pause" || key == "seeking" || key == "eof-reached" { playbackStateQueryCount += 1 }
        var value: Int32 = 0
        return mpv_get_property(handle, key, MPV_FORMAT_FLAG, &value) >= 0 && value != 0
    }
    func tracks() -> [[String: Any]] { list("track-list") }
    func list(_ property: String) -> [[String: Any]] {
        var node = mpv_node()
        guard mpv_get_property(handle, property, MPV_FORMAT_NODE, &node) >= 0 else { return [] }
        defer { mpv_free_node_contents(&node) }
        return Self.decode(node) as? [[String: Any]] ?? []
    }
    private static func decode(_ node: mpv_node) -> Any {
        switch node.format {
        case MPV_FORMAT_STRING: return node.u.string.map { String(cString: $0) } ?? ""
        case MPV_FORMAT_FLAG: return node.u.flag != 0
        case MPV_FORMAT_INT64: return Int(node.u.int64)
        case MPV_FORMAT_DOUBLE: return node.u.double_
        case MPV_FORMAT_NODE_ARRAY:
            guard let list = node.u.list?.pointee else { return [] as [Any] }
            return (0..<Int(list.num)).map { decode(list.values[$0]) }
        case MPV_FORMAT_NODE_MAP:
            guard let list = node.u.list?.pointee else { return [:] as [String: Any] }
            var result: [String: Any] = [:]
            for i in 0..<Int(list.num) { result[String(cString: list.keys[i]!)] = decode(list.values[i]) }
            return result
        default: return NSNull()
        }
    }
    private func refreshPlaybackState() {
        // Seed each newly loaded file once. Steady playback uses event payloads.
        playbackState = PlaybackState(paused: flag("pause"), seeking: flag("seeking"),
                                      atEnd: flag("eof-reached"), duration: number("duration"))
    }

    private func consumePlaybackProperty(_ event: mpv_event) {
        guard let property = event.data?.assumingMemoryBound(to: mpv_event_property.self).pointee else { return }
        if event.reply_userdata == 5 {
            playbackState.duration = property.format == MPV_FORMAT_DOUBLE
                ? property.data?.assumingMemoryBound(to: Double.self).pointee : nil
        } else if property.format == MPV_FORMAT_FLAG, let data = property.data {
            let value = data.assumingMemoryBound(to: Int32.self).pointee != 0
            switch event.reply_userdata {
            case 2: playbackState.paused = value
            case 3: playbackState.seeking = value
            case 4: playbackState.atEnd = value
            default: break
            }
        }
    }

    private func poll() {
        eventDrainCount += 1
        var playbackChanged = false
        while let event = mpv_wait_event(handle, 0)?.pointee, event.event_id != MPV_EVENT_NONE {
            switch event.event_id {
            case MPV_EVENT_LOG_MESSAGE:
                if let log = event.data?.assumingMemoryBound(to: mpv_event_log_message.self).pointee,
                   let message = log.text { fputs(message, stderr) }
            case MPV_EVENT_FILE_LOADED:
                refreshPlaybackState()
                onFileLoaded?()
                playbackChanged = true
            case MPV_EVENT_PROPERTY_CHANGE:
                if event.reply_userdata == 1 { onTracksChanged?() }
                else if (2...5).contains(event.reply_userdata) {
                    consumePlaybackProperty(event); playbackChanged = true
                }
            case MPV_EVENT_PLAYBACK_RESTART:
                // A very fast seek can finish before an observed seeking=true
                // value is emitted. Restart always ends the optimistic seek.
                playbackState.seeking = false; playbackChanged = true
            case MPV_EVENT_END_FILE:
                if let end = event.data?.assumingMemoryBound(to: mpv_event_end_file.self).pointee {
                    onEnd?(end.reason == MPV_END_FILE_REASON_EOF,
                           end.error < 0 ? String(cString: mpv_error_string(end.error)) : nil)
                }
            default: break
            }
        }
        // Publish a coherent batch rather than sampling between pause/EOF and
        // seeking changes that were already waiting together in the queue.
        if playbackChanged { onPlaybackStateChanged?() }
    }
}

/// mpv calls this from arbitrary threads, including inside client API calls.
/// Coalesce notifications and drain events only on the main run loop, including
/// while a slider or menu is tracking. Never call mpv from its wakeup callback.
private final class MPVEventWakeup {
    var onWakeup: (() -> Void)?
    private let lock = NSLock()
    private var pending = false

    func schedule() {
        lock.lock()
        let shouldSchedule = !pending
        pending = true
        lock.unlock()
        guard shouldSchedule else { return }
        RunLoop.main.perform(inModes: [.common, .modalPanel]) { [weak self] in
            guard let self else { return }
            self.lock.lock()
            self.pending = false
            self.lock.unlock()
            self.onWakeup?()
        }
        // Scheduling a block alone does not wake a sleeping run loop. At EOF
        // there is no playback timer to deliver it on our behalf.
        CFRunLoopWakeUp(CFRunLoopGetMain())
    }
}

enum PlayerError: LocalizedError {
    case message(String)
    var errorDescription: String? { if case .message(let text) = self { return text }; return nil }
}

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
