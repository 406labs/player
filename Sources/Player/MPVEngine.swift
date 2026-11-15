import AppKit
import CMpv
import MPVBridge
import OpenGL.GL3
import SwiftUI

final class MPVEngine {
    let handle: OpaquePointer
    var onFileLoaded: (() -> Void)?
    var onEnd: ((Bool, String?) -> Void)?
    var onTracksChanged: (() -> Void)?
    var onRendererReady: (() -> Void)?
    private var timer: Timer?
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
                             "sub-auto": "fuzzy", "osd-level": "0", "audio-display": "no"] {
            mpv_set_option_string(handle, key, value)
        }
        let status = mpv_initialize(handle)
        guard status >= 0 else {
            mpv_terminate_destroy(handle)
            throw PlayerError.message(String(cString: mpv_error_string(status)))
        }
        mpv_observe_property(handle, 1, "track-list", MPV_FORMAT_NONE)
        mpv_request_log_messages(handle, "warn")
        let timer = Timer(timeInterval: 0.05, repeats: true) { [weak self] _ in self?.poll() }
        self.timer = timer
        RunLoop.main.add(timer, forMode: .common)
    }

    deinit { timer?.invalidate(); mpv_terminate_destroy(handle) }

    @discardableResult func command(_ arguments: [String]) -> Int32 {
        let allocated = arguments.map { strdup($0) }
        defer { allocated.forEach { free($0) } }
        var pointers = allocated.map { UnsafePointer<CChar>($0) }; pointers.append(nil)
        return pointers.withUnsafeMutableBufferPointer { mpv_command(handle, $0.baseAddress) }
    }
    func set(_ key: String, _ value: String) { mpv_set_property_string(handle, key, value) }
    func number(_ key: String) -> Double? {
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
    private func poll() {
        while let event = mpv_wait_event(handle, 0)?.pointee, event.event_id != MPV_EVENT_NONE {
            switch event.event_id {
            case MPV_EVENT_LOG_MESSAGE:
                if let log = event.data?.assumingMemoryBound(to: mpv_event_log_message.self).pointee,
                   let message = log.text { fputs(message, stderr) }
            case MPV_EVENT_FILE_LOADED: onFileLoaded?()
            case MPV_EVENT_PROPERTY_CHANGE: onTracksChanged?()
            case MPV_EVENT_END_FILE:
                if let end = event.data?.assumingMemoryBound(to: mpv_event_end_file.self).pointee {
                    onEnd?(end.reason == MPV_END_FILE_REASON_EOF,
                           end.error < 0 ? String(cString: mpv_error_string(end.error)) : nil)
                }
            default: break
            }
        }
    }
}

enum PlayerError: LocalizedError {
    case message(String)
    var errorDescription: String? { if case .message(let text) = self { return text }; return nil }
}

final class VideoView: NSOpenGLView {
    private var renderer: OpaquePointer?
    private let engine: MPVEngine
    var onError: ((String) -> Void)?
    var onFullscreen: (() -> Void)?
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
        mpv_render_context_set_update_callback(renderer, { context in
            guard let context else { return }
            let view = Unmanaged<VideoView>.fromOpaque(context).takeUnretainedValue()
            RunLoop.main.perform(inModes: [.default, .eventTracking, .modalPanel]) { [weak view] in view?.needsDisplay = true }
        }, Unmanaged.passUnretained(self).toOpaque())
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
    }
    override func reshape() { super.reshape(); needsDisplay = true }
    override func mouseDown(with event: NSEvent) {
        if event.clickCount == 2 { onFullscreen?() }
        else if dragWindowOnMouseDown { window?.performDrag(with: event) }
    }
    func shutdown() {
        guard let renderer else { return }
        mpv_render_context_set_update_callback(renderer, nil, nil)
        openGLContext?.makeCurrentContext()
        mpv_render_context_free(renderer)
        self.renderer = nil
        engine.rendererReady = false
    }
    deinit { shutdown() }
}

final class VideoContainer: NSView {
    let video: VideoView
    var onDismantle: (() -> Void)?
    init(video: VideoView) {
        self.video = video
        super.init(frame: .zero)
        attachVideo()
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is not supported") }
    func attachVideo() {
        video.removeFromSuperview()
        video.frame = bounds; video.autoresizingMask = [.width, .height]
        addSubview(video)
        video.openGLContext?.update(); video.needsDisplay = true
    }
}

struct VideoSurface: NSViewRepresentable {
    let model: PlayerModel
    func makeNSView(context: Context) -> NSView {
        guard let view = VideoView(engine: model.engine) else {
            DispatchQueue.main.async { model.notice = "Could not create the video surface on this Mac." }
            return NSView()
        }
        view.onError = { [weak model] in model?.notice = $0 }
        view.onFullscreen = { NSApp.keyWindow?.toggleFullScreen(nil) }
        return VideoContainer(video: view)
    }
    func updateNSView(_ nsView: NSView, context: Context) {}
    static func dismantleNSView(_ nsView: NSView, coordinator: ()) {
        guard let container = nsView as? VideoContainer else { return }
        container.onDismantle?()
        container.video.shutdown()
    }
}
