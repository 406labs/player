import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerPresentation

/// Linux storage follows the XDG base directories: data under `$XDG_DATA_HOME/Player`
/// (default `~/.local/share/Player`), caches under `$XDG_CACHE_HOME/Player`.
enum LinuxEnvironment {
    static func storage(environment: [String: String] = ProcessInfo.processInfo.environment,
                        home: URL = FileManager.default.homeDirectoryForCurrentUser) -> StorageLocations {
        func base(_ variable: String, fallback: String) -> URL {
            // The spec ignores relative paths.
            if let value = environment[variable], value.hasPrefix("/") { return URL(fileURLWithPath: value, isDirectory: true) }
            return home.appendingPathComponent(fallback, isDirectory: true)
        }
        return StorageLocations(dataRoot: base("XDG_DATA_HOME", fallback: ".local/share").appendingPathComponent("Player", isDirectory: true),
                                cacheRoot: base("XDG_CACHE_HOME", fallback: ".cache").appendingPathComponent("Player", isDirectory: true),
                                playbackAttribute: RecordStore.defaultAttribute)
    }

    /// Intro and outro detection and subtitle transcripts run with the bundled ffmpeg, ffprobe and fpcalc;
    /// the other features that need helper tools have no Linux views yet.
    static let capabilities = PlatformCapabilities(introDetection: true, transcriptExtraction: true,
                                                   episodeOrdering: false, fileManagerProgress: false, subtitleStyling: false)

    static func make(application: UnsafeMutablePointer<AdwApplication>) -> PlatformEnvironment {
        PlatformEnvironment(scheduler: GLibScheduler.shared, storage: storage(), capabilities: capabilities,
                            displaySleep: IdleInhibitor(application: application),
                            revealer: LinuxFileRevealer(), filePicker: LinuxFilePicker(), windowTitle: LinuxWindowTitle(),
                            powerSource: LinuxPowerSource.connect(), softwareRendering: SoftwareRenderer.probe())
    }
}

/// Keeps the screen on through GTK, which uses the Wayland idle-inhibit protocol
/// or the GNOME session manager on X11.
final class IdleInhibitor: DisplaySleepInhibitor {
    private let application: UnsafeMutablePointer<AdwApplication>
    private var cookie: guint = 0
    weak var window: MainWindow?

    init(application: UnsafeMutablePointer<AdwApplication>) { self.application = application }

    func setInhibited(_ inhibited: Bool) {
        let app: UnsafeMutablePointer<GtkApplication> = cast(application)
        if inhibited {
            guard cookie == 0 else { return }
            cookie = gtk_application_inhibit(app, window.map { cast($0.window) }, GTK_APPLICATION_INHIBIT_IDLE, "Playing video")
        } else if cookie != 0 {
            gtk_application_uninhibit(app, cookie)
            cookie = 0
        }
    }
}

/// Shows files in the desktop's file manager through GTK, which uses its FileManager1 service or the portal.
final class LinuxFileRevealer: FileRevealer {
    weak var window: MainWindow?

    private var parent: UnsafeMutablePointer<GtkWindow>? { window.map { cast($0.window) } }

    /// Opens the folder of the first file with that file selected; GTK selects one file at a time.
    func reveal(_ files: [URL]) {
        guard let file = files.first else { return }
        withLauncher(for: file) { gtk_file_launcher_open_containing_folder($0, parent, nil, nil, nil) }
    }

    func openFolder(_ folder: URL) -> Bool {
        var isFolder: ObjCBool = false
        guard FileManager.default.fileExists(atPath: folder.path, isDirectory: &isFolder), isFolder.boolValue else { return false }
        withLauncher(for: folder) { gtk_file_launcher_launch($0, parent, nil, nil, nil) }
        return true
    }

    /// Runs `body` with a file launcher for `url`, released afterwards.
    private func withLauncher(for url: URL, _ body: (OpaquePointer?) -> Void) {
        let location = g_file_new_for_path(url.path)
        let launcher = gtk_file_launcher_new(location)
        body(launcher)
        g_object_unref(gpointer(launcher)); g_object_unref(gpointer(location))
    }
}

/// GTK's portal-aware file dialogs.
final class LinuxFilePicker: FilePicker {
    weak var window: MainWindow?

    private final class Pending {
        let completion: (URL?) -> Void
        init(_ completion: @escaping (URL?) -> Void) { self.completion = completion }
    }

    private static let finishOpen: GAsyncReadyCallback = { source, result, data in
        let pending = Unmanaged<Pending>.fromOpaque(data!).takeRetainedValue()
        let file = gtk_file_dialog_open_finish(OpaquePointer(source), result, nil)
        pending.completion(path(of: file))
    }

    private static let finishSave: GAsyncReadyCallback = { source, result, data in
        let pending = Unmanaged<Pending>.fromOpaque(data!).takeRetainedValue()
        let file = gtk_file_dialog_save_finish(OpaquePointer(source), result, nil)
        pending.completion(path(of: file))
    }

    private static let finishFolder: GAsyncReadyCallback = { source, result, data in
        let pending = Unmanaged<Pending>.fromOpaque(data!).takeRetainedValue()
        let file = gtk_file_dialog_select_folder_finish(OpaquePointer(source), result, nil)
        pending.completion(path(of: file))
    }

    private static func path(of file: OpaquePointer?) -> URL? {
        guard let file else { return nil }
        defer { g_object_unref(gpointer(file)) }
        guard let path = g_file_get_path(file) else { return nil }
        defer { g_free(path) }
        return URL(fileURLWithPath: String(cString: path))
    }

    private var parent: UnsafeMutablePointer<GtkWindow>? { window.map { cast($0.window) } }

    func pickMedia(title: String, extensions: [String], completion: @escaping (URL?) -> Void) {
        let dialog = gtk_file_dialog_new()
        gtk_file_dialog_set_title(dialog, title)
        let filter = gtk_file_filter_new()
        gtk_file_filter_set_name(filter, title == "Open subtitles" ? "Subtitles" : "Video and audio")
        for ext in extensions { gtk_file_filter_add_suffix(filter, ext) }
        let filters = g_list_store_new(gtk_file_filter_get_type())
        g_list_store_append(filters, gpointer(filter))
        gtk_file_dialog_set_filters(dialog, filters)
        gtk_file_dialog_open(dialog, parent, nil, Self.finishOpen, Unmanaged.passRetained(Pending(completion)).toOpaque())
        g_object_unref(gpointer(filters)); g_object_unref(gpointer(filter))
        g_object_unref(gpointer(dialog))
    }

    func pickSaveLocation(suggestedName: String, extensions: [String], completion: @escaping (URL?) -> Void) {
        let dialog = gtk_file_dialog_new()
        gtk_file_dialog_set_initial_name(dialog, suggestedName)
        gtk_file_dialog_save(dialog, parent, nil, Self.finishSave, Unmanaged.passRetained(Pending(completion)).toOpaque())
        g_object_unref(gpointer(dialog))
    }

    func pickFolder(title: String, prompt: String, completion: @escaping (URL?) -> Void) {
        let dialog = gtk_file_dialog_new()
        gtk_file_dialog_set_title(dialog, title)
        gtk_file_dialog_set_accept_label(dialog, prompt)
        gtk_file_dialog_select_folder(dialog, parent, nil, Self.finishFolder, Unmanaged.passRetained(Pending(completion)).toOpaque())
        g_object_unref(gpointer(dialog))
    }
}

final class LinuxWindowTitle: WindowTitleSink {
    weak var window: MainWindow?
    func setTitle(_ title: String) { window?.setTitle(title) }
}
