import Foundation

/// An in-memory engine for tests. It records what the model sends and lets the
/// test play mpv's part by setting properties and firing the callbacks.
public final class FakePlaybackEngine: PlaybackEngine {
    public var playbackState = PlaybackState()
    public var rendererReady = true
    public var path: String?

    public var onFileLoaded: (() -> Void)?
    public var onEnd: ((Bool, String?) -> Void)?
    public var onTracksChanged: (() -> Void)?
    public var onPlaybackStateChanged: (() -> Void)?
    public var onRendererReady: (() -> Void)?

    public private(set) var commands: [[String]] = []
    public private(set) var sets: [(key: String, value: String)] = []
    public private(set) var readCounts: [String: Int] = [:]
    public var numbers: [String: Double] = [:]
    public var strings: [String: String] = [:]
    public var flags: [String: Bool] = [:]
    public var trackList: [[String: Any]] = []
    public var lists: [String: [[String: Any]]] = [:]
    public var commandResult: Int32 = 0
    public private(set) var renderingQuality: VideoRenderingProfile?

    public init() {}

    @discardableResult public func command(_ arguments: [String]) -> Int32 {
        commands.append(arguments)
        if commandResult >= 0, arguments.first == "loadfile", arguments.count > 1 { path = arguments[1] }
        return commandResult
    }
    public func set(_ key: String, _ value: String) {
        sets.append((key, value))
        strings[key] = value
        if key == "pause" { playbackState.paused = value == "yes"; flags["pause"] = value == "yes" }
    }
    public func setAsync(_ key: String, _ value: String) { set(key, value) }
    public func number(_ key: String) -> Double? {
        readCounts[key, default: 0] += 1
        return numbers[key]
    }
    public func string(_ property: String) -> String? { strings[property] }
    public func flag(_ key: String) -> Bool { flags[key] ?? false }
    public func tracks() -> [[String: Any]] { trackList }
    public func list(_ property: String) -> [[String: Any]] { lists[property] ?? [] }
    public func applyRenderingQuality(_ quality: VideoRenderingProfile) { renderingQuality = quality }

    /// The last value the model set for `key`, if any.
    public func lastSet(_ key: String) -> String? { sets.last { $0.key == key }?.value }

    /// Plays mpv's part of loading: duration, tracks, then the loaded event.
    public func finishLoading(duration: Double, tracks: [[String: Any]] = []) {
        numbers["duration"] = duration
        trackList = tracks
        playbackState.duration = duration
        onFileLoaded?()
        onTracksChanged?()
        onPlaybackStateChanged?()
    }
}
