import Foundation

/// Command-line tools Player runs (ffmpeg, ffprobe, fpcalc).
/// macOS release builds ship them in `Contents/Helpers`; development builds use Homebrew's.
/// The Linux AppImage ships them beside the executable; a source build uses the system's.
public enum ExternalTool {
    public static func path(_ name: String) -> String? {
        #if os(Linux)
        path(name, in: searchDirectories(executable: Bundle.main.executableURL))
        #else
        path(name, in: [Bundle.main.bundleURL.appendingPathComponent("Contents/Helpers").path, "/opt/homebrew/bin", "/usr/local/bin"])
        #endif
    }

    static func path(_ name: String, in directories: [String]) -> String? {
        directories.map { URL(fileURLWithPath: $0).appendingPathComponent(name).path }
            .first { FileManager.default.isExecutableFile(atPath: $0) }
    }

    #if os(Linux)
    static func searchDirectories(executable: URL?) -> [String] {
        (executable.map { [$0.deletingLastPathComponent().path] } ?? []) + ["/usr/bin", "/usr/local/bin"]
    }
    #endif
}
