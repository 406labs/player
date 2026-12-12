import CMpv
import Foundation
import PlayerCore
import PlayerEngine

/// The cover the media controls show: one frame of the open file, saved as a JPEG, once per open.
/// A failed capture leaves the file without a cover.
final class CoverArt {
    /// A resumed file shows the frame at its resume position almost at once.
    static let resumedDelay: TimeInterval = 1
    /// Files often open on black, so a file played from the start waits for its first scene.
    static let startDelay: TimeInterval = 5

    private(set) var url: URL?
    var onChange: (() -> Void)?

    private let engine: PlaybackEngine
    private let scheduler: MainScheduler
    private let directory: URL
    private var media: UUID?
    private var scheduled = false
    private var pending: SchedulerToken?

    init(engine: PlaybackEngine, scheduler: MainScheduler, directory: URL) {
        self.engine = engine; self.scheduler = scheduler; self.directory = directory
        // Covers only live while their file is open; drop any a previous run left behind.
        try? FileManager.default.removeItem(at: directory)
    }

    /// Follows the open file: a new `media` drops the previous cover and captures one for it.
    func follow(media: UUID?, hasVideo: Bool, resumed: Bool) {
        if media != self.media { self.media = media; scheduled = false; clear() }
        guard let media, hasVideo, !scheduled else { return }
        scheduled = true
        pending = scheduler.schedule(after: resumed ? Self.resumedDelay : Self.startDelay) { [weak self] in
            self?.capture(media)
        }
    }

    /// Cancels a pending capture and deletes the current cover.
    func stop() { media = nil; clear() }

    private func capture(_ media: UUID) {
        guard media == self.media else { return }
        let file = directory.appendingPathComponent("\(media.uuidString).jpg")
        try? FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        // mpv picks the image format from the extension and writes before the command returns.
        if engine.command(["screenshot-to-file", file.path, "video"]) >= 0,
           FileManager.default.fileExists(atPath: file.path) {
            publish(file, for: media)
            return
        }
        // Without the render API's advanced control, mpv screenshots only software-decoded
        // frames, so a hardware-decoded file is read again for that one frame.
        guard let path = engine.path else { return }
        let position = engine.number("time-pos") ?? 0
        let scheduler = self.scheduler
        DispatchQueue.global(qos: .utility).async { [weak self] in
            guard Self.decodeFrame(of: path, at: position, to: file) else { return }
            scheduler.perform { self?.publish(file, for: media) }
        }
    }

    private func publish(_ file: URL, for media: UUID) {
        guard media == self.media else { try? FileManager.default.removeItem(at: file); return }
        url = file
        onChange?()
    }

    private func clear() {
        pending?.cancel(); pending = nil
        guard let url else { return }
        try? FileManager.default.removeItem(at: url)
        self.url = nil
        onChange?()
    }

    /// Decodes the frame at `seconds` in software with a headless mpv and writes it to `file` as a JPEG.
    /// Blocks until mpv finishes, so it runs off the main thread.
    static func decodeFrame(of path: String, at seconds: Double, to file: URL) -> Bool {
        guard let handle = mpv_create() else { return false }
        defer { mpv_terminate_destroy(handle) }
        let folder = file.deletingLastPathComponent().appendingPathComponent(".\(UUID().uuidString)", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: folder) }
        guard (try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)) != nil else { return false }
        let options = ["config": "no", "terminal": "no", "vo": "image", "vo-image-format": "jpg",
                       "vo-image-outdir": folder.path, "frames": "1", "start": "\(max(0, seconds))",
                       "hr-seek": "yes", "hwdec": "no", "audio": "no", "sid": "no"]
        for (key, value) in options { mpv_set_option_string(handle, key, value) }
        guard mpv_initialize(handle) >= 0 else { return false }
        let command: [String] = ["loadfile", path]
        let arguments: [UnsafeMutablePointer<CChar>?] = command.map { strdup($0) }
        defer { arguments.forEach { free($0) } }
        var pointers: [UnsafePointer<CChar>?] = arguments.map { UnsafePointer($0) }
        pointers.append(nil)
        guard pointers.withUnsafeMutableBufferPointer({ mpv_command(handle, $0.baseAddress) }) >= 0 else { return false }
        let deadline = Date().addingTimeInterval(10)
        while Date() < deadline, let event = mpv_wait_event(handle, 1) {
            if event.pointee.event_id == MPV_EVENT_END_FILE || event.pointee.event_id == MPV_EVENT_SHUTDOWN { break }
        }
        let frame = folder.appendingPathComponent("00000001.jpg")
        return (try? FileManager.default.moveItem(at: frame, to: file)) != nil
    }
}
