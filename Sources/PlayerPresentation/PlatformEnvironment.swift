import Foundation
import PlayerCore

/// Where a platform keeps Player's data. macOS keeps today's locations byte for byte.
public struct StorageLocations: Sendable {
    public var playbackRecords: URL
    public var playbackAttribute: String
    public var historyFile: URL
    public var introCache: URL
    public var episodeCache: URL

    public init(playbackRecords: URL, playbackAttribute: String, historyFile: URL, introCache: URL, episodeCache: URL) {
        self.playbackRecords = playbackRecords
        self.playbackAttribute = playbackAttribute
        self.historyFile = historyFile
        self.introCache = introCache
        self.episodeCache = episodeCache
    }

    /// Everything lives under one application-data folder, as on macOS today.
    public init(dataRoot: URL, cacheRoot: URL, playbackAttribute: String = RecordStore.defaultAttribute) {
        self.init(playbackRecords: dataRoot.appendingPathComponent("Playback", isDirectory: true),
                  playbackAttribute: playbackAttribute,
                  historyFile: dataRoot.appendingPathComponent("History.json"),
                  introCache: dataRoot.appendingPathComponent("Intros", isDirectory: true),
                  episodeCache: cacheRoot.appendingPathComponent("TVmaze", isDirectory: true))
    }
}

/// Features that depend on helper tools or on views a platform doesn't have yet.
public struct PlatformCapabilities: Sendable {
    /// Intro/outro detection runs ffmpeg and fpcalc.
    public var introDetection: Bool
    /// Transcript extraction for embedded subtitles runs ffmpeg.
    public var transcriptExtraction: Bool
    /// Episode ordering reads TVmaze preferences and metadata.
    public var episodeOrdering: Bool
    /// Finder tags and comments track watch progress.
    public var finderTracking: Bool
    /// Subtitle outline and background properties need mpv 0.38 or later.
    public var subtitleStyling: Bool

    public init(introDetection: Bool, transcriptExtraction: Bool, episodeOrdering: Bool,
                finderTracking: Bool, subtitleStyling: Bool) {
        self.introDetection = introDetection
        self.transcriptExtraction = transcriptExtraction
        self.episodeOrdering = episodeOrdering
        self.finderTracking = finderTracking
        self.subtitleStyling = subtitleStyling
    }

    public static let all = PlatformCapabilities(introDetection: true, transcriptExtraction: true,
                                                 episodeOrdering: true, finderTracking: true, subtitleStyling: true)
    public static let none = PlatformCapabilities(introDetection: false, transcriptExtraction: false,
                                                  episodeOrdering: false, finderTracking: false, subtitleStyling: false)
}

/// Keeps the display awake while video plays.
public protocol DisplaySleepInhibitor: AnyObject {
    func setInhibited(_ inhibited: Bool)
}

/// Opens a file manager window with the given files selected.
public protocol FileRevealer: AnyObject {
    func reveal(_ files: [URL])
}

/// Shows the platform's open and save panels. Each calls `completion` with nil when cancelled.
public protocol FilePicker: AnyObject {
    func pickMedia(title: String, extensions: [String], completion: @escaping (URL?) -> Void)
    func pickSaveLocation(suggestedName: String, extensions: [String], completion: @escaping (URL?) -> Void)
    func pickFolder(title: String, prompt: String, completion: @escaping (URL?) -> Void)
}

/// Shows text in the player window's title.
public protocol WindowTitleSink: AnyObject {
    func setTitle(_ title: String)
}

/// Writes watch progress where the platform's file manager shows it (Finder tags and comments).
public protocol FinderProgressService: AnyObject {
    var onError: ((String) -> Void)? { get set }
    var onErrorResolved: ((String) -> Void)? { get set }
    /// Called when tags or comments become enabled, so the open file can be marked at once.
    var onEnabled: ((_ tags: Bool, _ comments: Bool) -> Void)? { get set }
    func markOpened(_ media: URL)
    func saveProgress(media: URL, position: Double, duration: Double)
    func flush(completion: @escaping () -> Void)
}

/// Reports whether the machine runs on external power.
public protocol PowerSourceService: AnyObject {
    var isOnACPower: Bool { get }
    /// Called on the main thread whenever the power source changes.
    var onChange: (() -> Void)? { get set }
}

/// The services, storage and feature switches a platform supplies to shared code.
public final class PlatformEnvironment {
    public let scheduler: MainScheduler
    public let storage: StorageLocations
    public let capabilities: PlatformCapabilities
    public var displaySleep: DisplaySleepInhibitor
    public var revealer: FileRevealer
    public var filePicker: FilePicker
    public var windowTitle: WindowTitleSink
    public var finderProgress: FinderProgressService
    public var powerSource: PowerSourceService

    public init(scheduler: MainScheduler, storage: StorageLocations, capabilities: PlatformCapabilities,
                displaySleep: DisplaySleepInhibitor = NoDisplaySleepInhibitor(),
                revealer: FileRevealer = NoFileRevealer(),
                filePicker: FilePicker = NoFilePicker(),
                windowTitle: WindowTitleSink = NoWindowTitle(),
                finderProgress: FinderProgressService = NoFinderProgress(),
                powerSource: PowerSourceService = AlwaysOnACPower()) {
        self.scheduler = scheduler
        self.storage = storage
        self.capabilities = capabilities
        self.displaySleep = displaySleep
        self.revealer = revealer
        self.filePicker = filePicker
        self.windowTitle = windowTitle
        self.finderProgress = finderProgress
        self.powerSource = powerSource
    }
}

// No-op services for platforms that don't support a feature yet.

public final class NoDisplaySleepInhibitor: DisplaySleepInhibitor {
    public init() {}
    public func setInhibited(_ inhibited: Bool) {}
}

public final class NoFileRevealer: FileRevealer {
    public init() {}
    public func reveal(_ files: [URL]) {}
}

public final class NoFilePicker: FilePicker {
    public init() {}
    public func pickMedia(title: String, extensions: [String], completion: @escaping (URL?) -> Void) { completion(nil) }
    public func pickSaveLocation(suggestedName: String, extensions: [String], completion: @escaping (URL?) -> Void) { completion(nil) }
    public func pickFolder(title: String, prompt: String, completion: @escaping (URL?) -> Void) { completion(nil) }
}

public final class NoWindowTitle: WindowTitleSink {
    public init() {}
    public func setTitle(_ title: String) {}
}

public final class NoFinderProgress: FinderProgressService {
    public init() {}
    public var onError: ((String) -> Void)?
    public var onErrorResolved: ((String) -> Void)?
    public var onEnabled: ((Bool, Bool) -> Void)?
    public func markOpened(_ media: URL) {}
    public func saveProgress(media: URL, position: Double, duration: Double) {}
    public func flush(completion: @escaping () -> Void) { completion() }
}

public final class AlwaysOnACPower: PowerSourceService {
    public init() {}
    public var isOnACPower: Bool { true }
    public var onChange: (() -> Void)?
}
