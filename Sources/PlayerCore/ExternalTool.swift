import Foundation

/// Command-line tools Player runs (ffmpeg, ffprobe, fpcalc).
/// Release builds ship them in `Contents/Helpers`; development builds use Homebrew's.
public enum ExternalTool {
    public static func path(_ name: String) -> String? {
        let bundled = Bundle.main.bundleURL.appendingPathComponent("Contents/Helpers/\(name)").path
        return [bundled, "/opt/homebrew/bin/\(name)", "/usr/local/bin/\(name)"]
            .first { FileManager.default.isExecutableFile(atPath: $0) }
    }
}
