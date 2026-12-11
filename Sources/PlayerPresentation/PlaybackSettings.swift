import Foundation
import Observation
import PlayerCore
import PlayerEngine

public enum NextFileBehavior: String, CaseIterable {
    case ask, always, history, never

    public var title: String {
        switch self {
        case .ask: return "Ask every time"
        case .always: return "Always load next"
        case .history: return "Return to history"
        case .never: return "Never load next"
        }
    }
}

/// The app's light or dark style. System follows the desktop setting.
public enum AppearanceMode: String, CaseIterable {
    case system, light, dark

    public var title: String {
        switch self {
        case .system: return "System"
        case .light: return "Light"
        case .dark: return "Dark"
        }
    }
}

/// The settings the player model reads and writes. macOS keeps them in its full
/// preferences object; other platforms use `PlaybackPreferences`. Both store the
/// same UserDefaults keys.
public protocol PlaybackSettings: AnyObject {
    var rememberVolume: Bool { get }
    var storedVolume: Double { get set }
    var unmutedVolume: Double { get set }
    var rememberTrackChoices: Bool { get }
    var trackPreferences: TrackPreferences { get set }
    var nextFileBehavior: NextFileBehavior { get set }
    var videoRenderingQuality: VideoRenderingQuality { get }
    var autoSkipIntros: Bool { get }
    var autoSkipOutros: Bool { get }
    var subtitleFont: String { get }
    var subtitleSize: Double { get }
    var subtitleOutline: Double { get }
    var subtitleBackground: Double { get }
    var subtitlePosition: Double { get }
    var overrideASS: Bool { get }
    var tvmazeEpisodeOrder: Bool { get }
    var tvmazeOptions: TVmazeOptions { get }
    /// Sent when any setting changes, so each open model can reapply engine options.
    /// Several models may share one settings object, so this is a multicast signal.
    var changed: Signal { get }
}

/// UserDefaults-backed playback settings for platforms without the macOS preferences object.
@Observable
public final class PlaybackPreferences: PlaybackSettings {
    @ObservationIgnored private let defaults: UserDefaults
    @ObservationIgnored public let changed = Signal()

    public var rememberVolume: Bool { didSet { save() } }
    // Volume moves in small steps during playback; the app writes it to disk when it quits.
    public var storedVolume: Double { didSet { save(toDisk: false) } }
    public var unmutedVolume: Double { didSet { save(toDisk: false) } }
    public var rememberTrackChoices: Bool { didSet { save() } }
    public var trackPreferences: TrackPreferences {
        didSet {
            if let data = try? JSONEncoder().encode(trackPreferences) { defaults.set(data, forKey: "trackPreferences") }
            persist()
        }
    }
    public var nextFileBehavior: NextFileBehavior { didSet { save() } }
    public var videoRenderingQuality: VideoRenderingQuality { didSet { save() } }
    public var autoSkipIntros: Bool { didSet { save() } }
    public var autoSkipOutros: Bool { didSet { save() } }
    /// Megabytes of intro and outro fingerprints to keep; 0 keeps none. Only stored here:
    /// the app applies it to the fingerprint store.
    public var fingerprintStorageMB: Int { didSet { save() } }
    public static let fingerprintStorageOptions = [0, 25, 50, 100, 250, 500, 1000]
    /// Kept outside the playback dictionary, which the macOS app shares with these settings,
    /// so restoring playback defaults leaves it alone.
    public var appearance: AppearanceMode {
        didSet {
            defaults.set(appearance.rawValue, forKey: "appearance")
            persist(notify: false)
        }
    }
    public var subtitleFont: String { didSet { save() } }
    public var subtitleSize: Double { didSet { save() } }
    public var subtitleOutline: Double { didSet { save() } }
    public var subtitleBackground: Double { didSet { save() } }
    public var subtitlePosition: Double { didSet { save() } }
    public var overrideASS: Bool { didSet { save() } }
    public var tvmazeEpisodeOrder: Bool { false }
    public var tvmazeOptions: TVmazeOptions { TVmazeOptions() }

    /// Keys and value ranges match the macOS preferences, so a shared store reads the same.
    public init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        let playback = defaults.dictionary(forKey: "playbackPreferences") ?? [:]
        rememberVolume = playback["rememberVolume"] as? Bool ?? true
        storedVolume = min(100, max(0, playback["volume"] as? Double ?? 80))
        unmutedVolume = min(100, max(1, playback["unmutedVolume"] as? Double ?? 80))
        rememberTrackChoices = playback["rememberTrackChoices"] as? Bool ?? true
        trackPreferences = defaults.data(forKey: "trackPreferences")
            .flatMap { try? JSONDecoder().decode(TrackPreferences.self, from: $0) } ?? TrackPreferences()
        nextFileBehavior = (playback["nextFileBehavior"] as? String).flatMap(NextFileBehavior.init(rawValue:)) ?? .ask
        videoRenderingQuality = (playback["videoRenderingQuality"] as? String).flatMap(VideoRenderingQuality.init(rawValue:)) ?? .efficient
        autoSkipIntros = playback["autoSkipIntros"] as? Bool ?? false
        autoSkipOutros = playback["autoSkipOutros"] as? Bool ?? false
        let storageMB = playback["fingerprintStorageMB"] as? Int ?? 100
        fingerprintStorageMB = Self.fingerprintStorageOptions.contains(storageMB) ? storageMB : 100
        appearance = defaults.string(forKey: "appearance").flatMap(AppearanceMode.init(rawValue:)) ?? .system
        subtitleFont = playback["subtitleFont"] as? String ?? "sans-serif"
        subtitleSize = min(80, max(16, playback["subtitleSize"] as? Double ?? 40))
        subtitleOutline = min(6, max(0, playback["subtitleOutline"] as? Double ?? 2))
        subtitleBackground = min(1, max(0, playback["subtitleBackground"] as? Double ?? 0))
        subtitlePosition = min(100, max(0, playback["subtitlePosition"] as? Double ?? 100))
        overrideASS = playback["overrideASS"] as? Bool ?? false
    }

    private func save(toDisk: Bool = true) {
        // Keep keys this object doesn't own (e.g. macOS-only timeline previews) intact.
        var playback = defaults.dictionary(forKey: "playbackPreferences") ?? [:]
        playback["rememberVolume"] = rememberVolume
        playback["volume"] = storedVolume
        playback["unmutedVolume"] = unmutedVolume
        playback["rememberTrackChoices"] = rememberTrackChoices
        playback["nextFileBehavior"] = nextFileBehavior.rawValue
        playback["videoRenderingQuality"] = videoRenderingQuality.rawValue
        playback["autoSkipIntros"] = autoSkipIntros
        playback["autoSkipOutros"] = autoSkipOutros
        playback["fingerprintStorageMB"] = fingerprintStorageMB
        playback["subtitleFont"] = subtitleFont
        playback["subtitleSize"] = subtitleSize
        playback["subtitleOutline"] = subtitleOutline
        playback["subtitleBackground"] = subtitleBackground
        playback["subtitlePosition"] = subtitlePosition
        playback["overrideASS"] = overrideASS
        defaults.set(playback, forKey: "playbackPreferences")
        persist(toDisk: toDisk)
    }

    /// Foundation on Linux writes settings to disk only when asked; a crash must not lose a settings change.
    /// Appearance does not notify: the player has nothing to reapply for it.
    private func persist(toDisk: Bool = true, notify: Bool = true) {
        if toDisk { defaults.synchronize() }
        if notify { changed.send() }
    }

    /// The macOS playback defaults, minus timeline previews, which only macOS has. Appearance is left alone.
    public func resetPlayback() {
        rememberVolume = true; storedVolume = 80; unmutedVolume = 80; nextFileBehavior = .ask
        rememberTrackChoices = true; trackPreferences = TrackPreferences()
        videoRenderingQuality = .efficient
        autoSkipIntros = false; autoSkipOutros = false; fingerprintStorageMB = 100
    }
}
