import Foundation

/// mpv's playback flags, kept current from observed property events.
public struct PlaybackState: Equatable {
    public var paused = true
    public var seeking = false
    public var atEnd = false
    public var duration: Double?
    public init(paused: Bool = true, seeking: Bool = false, atEnd: Bool = false, duration: Double? = nil) {
        self.paused = paused; self.seeking = seeking; self.atEnd = atEnd; self.duration = duration
    }
}

/// What the player model needs from a playback engine. `MPVEngine` is the real one;
/// tests drive the model with `FakePlaybackEngine`.
public protocol PlaybackEngine: AnyObject {
    var playbackState: PlaybackState { get }
    var rendererReady: Bool { get }
    var path: String? { get }

    var onFileLoaded: (() -> Void)? { get set }
    var onEnd: ((Bool, String?) -> Void)? { get set }
    var onTracksChanged: (() -> Void)? { get set }
    var onPlaybackStateChanged: (() -> Void)? { get set }
    var onRendererReady: (() -> Void)? { get set }

    @discardableResult func command(_ arguments: [String]) -> Int32
    func set(_ key: String, _ value: String)
    func setAsync(_ key: String, _ value: String)
    func number(_ key: String) -> Double?
    func string(_ property: String) -> String?
    func flag(_ key: String) -> Bool
    func tracks() -> [[String: Any]]
    func list(_ property: String) -> [[String: Any]]
    func applyRenderingQuality(_ quality: VideoRenderingProfile)
}
