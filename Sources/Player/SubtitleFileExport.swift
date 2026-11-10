import Foundation
import PlayerCore

/// Run on a background queue; external scripts are preserved without transcoding.
enum SubtitleFileExport {
    static func styledSource(media: URL, track: MediaTrack) throws -> String {
        if let file = track.externalFile {
            guard let text = Subtitles.decode(try Data(contentsOf: URL(fileURLWithPath: file))) else {
                throw PlayerError.message("Could not decode this subtitle file.")
            }
            return text
        }
        guard let executable = ["/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg"].first(where: { FileManager.default.isExecutableFile(atPath: $0) }),
              let index = track.streamIndex else { throw PlayerError.message("FFmpeg is required to export this embedded subtitle track.") }
        let temporary = FileManager.default.temporaryDirectory.appendingPathComponent("player-ass-\(UUID().uuidString).ass")
        defer { try? FileManager.default.removeItem(at: temporary) }
        let process = Process()
        process.executableURL = URL(fileURLWithPath: executable)
        process.arguments = ["-nostdin", "-v", "error", "-i", media.path, "-map", "0:\(index)", "-c:s", "copy", "-f", "ass", "-y", temporary.path]
        process.standardOutput = FileHandle.nullDevice; process.standardError = FileHandle.nullDevice
        try process.run(); process.waitUntilExit()
        guard process.terminationStatus == 0, let text = Subtitles.decode(try Data(contentsOf: temporary)) else {
            throw PlayerError.message("Could not extract the original ASS subtitle track.")
        }
        return text
    }
}
