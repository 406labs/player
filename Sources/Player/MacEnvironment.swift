import AppKit
import Combine
import Foundation
import PlayerCore
import PlayerEngine
import PlayerPresentation
import UniformTypeIdentifiers

/// The macOS services shared code reaches through `PlatformEnvironment`.
enum MacEnvironment {
    static func make(metadataEnabled: Bool, powerSource: PowerSourceMonitor) -> PlatformEnvironment {
        HUDVisibility.prefersReducedMotion = { NSWorkspace.shared.accessibilityDisplayShouldReduceMotion }
        let support = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Player", isDirectory: true)
        let caches = FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Player", isDirectory: true)
        var storage = StorageLocations(dataRoot: support, cacheRoot: caches)
        // Smoke tests keep fingerprints in a temporary folder.
        storage.introCache = PlayerPreferences.episodeCacheDirectory
        return PlatformEnvironment(scheduler: RunLoopScheduler.shared, storage: storage, capabilities: .all,
                                   revealer: MacFileRevealer(), filePicker: MacFilePicker(),
                                   windowTitle: MacWindowTitle(),
                                   fileManagerProgress: MacFinderProgress(metadataEnabled: metadataEnabled),
                                   powerSource: powerSource)
    }
}

extension PlayerModel {
    /// The macOS player: mpv, the shared preferences object and the macOS services.
    convenience init(metadataEnabled: Bool = true, historyFile: URL? = nil,
                     powerSource: PowerSourceMonitor = PowerSourceMonitor()) throws {
        self.init(environment: MacEnvironment.make(metadataEnabled: metadataEnabled, powerSource: powerSource),
                  settings: PlayerPreferences.shared, engine: try MPVEngine(),
                  metadataEnabled: metadataEnabled, historyFile: historyFile)
    }

    /// The real engine, for the video view and smoke tests that read mpv's counters.
    var mpv: MPVEngine { engine as! MPVEngine }
}

final class MacFileRevealer: FileRevealer {
    func reveal(_ files: [URL]) { NSWorkspace.shared.activateFileViewerSelecting(files) }
    func openFolder(_ folder: URL) -> Bool { NSWorkspace.shared.selectFile(nil, inFileViewerRootedAtPath: folder.path) }
}

final class MacFilePicker: FilePicker {
    func pickMedia(title: String, extensions: [String], completion: @escaping (URL?) -> Void) {
        let panel = NSOpenPanel()
        panel.title = title
        panel.canChooseDirectories = false; panel.allowsMultipleSelection = false
        panel.allowedContentTypes = extensions.compactMap { UTType(filenameExtension: $0) }
        panel.begin { completion($0 == .OK ? panel.url : nil) }
    }

    func pickSaveLocation(suggestedName: String, extensions: [String], completion: @escaping (URL?) -> Void) {
        let panel = NSSavePanel()
        panel.allowedContentTypes = extensions.map { UTType(filenameExtension: $0) ?? .plainText }
        panel.nameFieldStringValue = suggestedName
        panel.begin { completion($0 == .OK ? panel.url : nil) }
    }

    func pickFolder(title: String, prompt: String, completion: @escaping (URL?) -> Void) {
        let panel = NSOpenPanel()
        panel.title = title
        panel.prompt = prompt
        panel.canChooseFiles = false; panel.canChooseDirectories = true
        panel.canCreateDirectories = true; panel.allowsMultipleSelection = false
        let complete: (NSApplication.ModalResponse) -> Void = { completion($0 == .OK ? panel.url : nil) }
        if let window = NSApp.keyWindow { panel.beginSheetModal(for: window, completionHandler: complete) }
        else { panel.begin(completionHandler: complete) }
    }
}

final class MacWindowTitle: WindowTitleSink {
    func setTitle(_ title: String) {
        // History belongs to the player, even when a sheet or Settings has focus.
        (NSApp.windows.first(where: { $0 is PlayerWindow }) ?? NSApp.windows.first)?.title = title
    }
}

/// Finder tags and comments, configured from the Integrations settings.
final class MacFinderProgress: FileManagerProgressService {
    let tracking = FinderTracking()
    private let metadataEnabled: Bool
    private var subscription: AnyCancellable?
    var onError: ((String) -> Void)? { didSet { tracking.onError = onError } }
    var onErrorResolved: ((String) -> Void)? { didSet { tracking.onErrorResolved = onErrorResolved } }
    var onEnabled: ((Bool, Bool) -> Void)?

    init(metadataEnabled: Bool) {
        self.metadataEnabled = metadataEnabled
        let preferences = PlayerPreferences.shared
        subscription = preferences.$finderTags.combineLatest(preferences.$finderComments, preferences.$finderTagColor)
            .sink { [weak self] tags, comments, color in
                guard let self else { return }
                let enabled = self.tracking.configure(tags: metadataEnabled && tags, comments: metadataEnabled && comments, color: color)
                if enabled.tags || enabled.comments { self.onEnabled?(enabled.tags, enabled.comments) }
            }
    }

    func markOpened(_ media: URL) { tracking.markOpened(media) }
    func saveProgress(media: URL, position: Double, duration: Double) {
        tracking.saveProgress(media: media, position: position, duration: duration)
    }
    func flush(completion: @escaping () -> Void) { tracking.flush(completion: completion) }
}

extension PowerSourceMonitor: PowerSourceService {}
