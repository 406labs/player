import CMpv
import Foundation
import PlayerCore

public final class MPVEngine: PlaybackEngine {
    public let handle: OpaquePointer
    public private(set) var playbackState = PlaybackState()
    public private(set) var playbackStateQueryCount = 0
    public private(set) var positionQueryCount = 0
    public var onFileLoaded: (() -> Void)?
    public var onEnd: ((Bool, String?) -> Void)?
    public var onTracksChanged: (() -> Void)?
    public var onPlaybackStateChanged: (() -> Void)?
    public var onRendererReady: (() -> Void)?
    private let eventWakeup: MPVEventWakeup
    public private(set) var eventDrainCount = 0
    public var validateFrames = false
    public var renderedVideo = false
    public var renderedFrames = 0
    public var rendererReady = false

    /// `scheduler` must accept `perform` calls from any thread: mpv wakes the client from its own threads.
    public init(scheduler: MainScheduler) throws {
        eventWakeup = MPVEventWakeup(scheduler: scheduler)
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

    @discardableResult public func command(_ arguments: [String]) -> Int32 {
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
    public func applyRenderingQuality(_ quality: VideoRenderingProfile) {
        for (key, value) in quality.mpvOptions { set(key, value) }
    }

    public func set(_ key: String, _ value: String) {
        let result = mpv_set_property_string(handle, key, value)
        // User actions may sample immediately, before the change event drains.
        if result >= 0, key == "pause" {
            if value == "yes" { playbackState.paused = true }
            else if value == "no" { playbackState.paused = false }
        }
    }
    /// Animation-driven properties must not wait for the playback thread.
    public func setAsync(_ key: String, _ value: String) {
        value.withCString { string in
            var pointer: UnsafePointer<CChar>? = string
            _ = mpv_set_property_async(handle, 0, key, MPV_FORMAT_STRING, &pointer)
        }
    }
    public func number(_ key: String) -> Double? {
        if key == "duration" { playbackStateQueryCount += 1 }
        if key == "time-pos" { positionQueryCount += 1 }
        var value = Double(0)
        return mpv_get_property(handle, key, MPV_FORMAT_DOUBLE, &value) >= 0 ? value : nil
    }
    public var path: String? { string("path") }
    public func string(_ property: String) -> String? {
        guard let value = mpv_get_property_string(handle, property) else { return nil }
        defer { mpv_free(value) }
        return String(cString: value)
    }
    public func flag(_ key: String) -> Bool {
        if key == "pause" || key == "seeking" || key == "eof-reached" { playbackStateQueryCount += 1 }
        var value: Int32 = 0
        return mpv_get_property(handle, key, MPV_FORMAT_FLAG, &value) >= 0 && value != 0
    }
    public func tracks() -> [[String: Any]] { list("track-list") }
    public func list(_ property: String) -> [[String: Any]] {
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
/// Coalesce notifications and drain events only on the main thread, including
/// while a slider or menu is tracking. Never call mpv from its wakeup callback.
private final class MPVEventWakeup {
    var onWakeup: (() -> Void)?
    private let scheduler: MainScheduler
    private let lock = NSLock()
    private var pending = false
    init(scheduler: MainScheduler) { self.scheduler = scheduler }

    func schedule() {
        lock.lock()
        let shouldSchedule = !pending
        pending = true
        lock.unlock()
        guard shouldSchedule else { return }
        scheduler.perform { [weak self] in
            guard let self else { return }
            self.lock.lock()
            self.pending = false
            self.lock.unlock()
            self.onWakeup?()
        }
    }
}

public enum PlayerError: LocalizedError {
    case message(String)
    public var errorDescription: String? { if case .message(let text) = self { return text }; return nil }
}

