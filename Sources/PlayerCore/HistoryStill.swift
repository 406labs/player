import Foundation

/// One ffmpeg frame per history card, as JPEG bytes each platform turns into its own image.
/// Requests run one at a time, and decoded frames stay in a bounded, memory-only cache.
public final class HistoryStill: @unchecked Sendable {
    public static let shared = HistoryStill()
    /// Frames for a trim timeline: to the millisecond, with their own queue and cache so
    /// scrolling a timeline never pushes out the history cards' frames.
    public static let timeline = HistoryStill(precise: true)

    private let ffmpeg: @Sendable () -> String?
    private let precise: Bool
    private let queue = DispatchQueue(label: "player.history-stills", qos: .utility)
    // NSCache is thread-safe.
    private let cache = NSCache<NSString, NSData>()
    // Frames ffmpeg failed or timed out on, so a history rebuild does not run it again for the same file.
    private let failures = NSCache<NSString, NSString>()

    init(ffmpeg: @escaping @Sendable () -> String? = { ExternalTool.path("ffmpeg") }, precise: Bool = false) {
        self.ffmpeg = ffmpeg
        self.precise = precise
        cache.countLimit = 32
        cache.totalCostLimit = 12 * 1024 * 1024
        failures.countLimit = 256
    }

    /// The saved position while the file is unfinished and past its first second, otherwise 30% of the duration.
    public static func sampleTime(for entry: PlaybackHistoryEntry) -> Double {
        entry.position > 1 && !entry.isFinished ? entry.position : entry.duration * 0.3
    }

    public func frame(media: URL, time: Double) async -> Data? {
        let job = Job()
        let time = precise ? (time * 1000).rounded(.down) / 1000 : floor(time)
        return await withTaskCancellationHandler {
            await withCheckedContinuation { continuation in
                queue.async { continuation.resume(returning: self.extract(media: media, time: time, job: job)) }
            }
        } onCancel: { job.cancel() }
    }

    private func extract(media: URL, time: Double, job: Job) -> Data? {
        guard !job.isCancelled, FileManager.default.isReadableFile(atPath: media.path) else { return nil }
        let stream = "0:v:0"
        // URL caches resource values on macOS, so a file changed since the last read would keep its old key.
        var current = media
        current.removeAllCachedResourceValues()
        let values = try? current.resourceValues(forKeys: [.contentModificationDateKey, .fileSizeKey])
        let key = "\(media.path):\(values?.contentModificationDate?.timeIntervalSince1970 ?? 0):\(values?.fileSize ?? 0):\(stream):\(time)" as NSString
        if let data = cache.object(forKey: key) { return data as Data }
        if failures.object(forKey: key) != nil { return nil }
        guard let executable = ffmpeg() else { return nil }
        let process = Process()
        let file = FileManager.default.temporaryDirectory.appendingPathComponent("player-thumbnail-\(UUID().uuidString).jpg")
        defer { try? FileManager.default.removeItem(at: file) }
        process.executableURL = URL(fileURLWithPath: executable)
        // Preserve frames before the target. At output time zero, fps selects the frame
        // covering the requested millisecond even when the next frame starts a new scene.
        // A container can round its last packet's end down. Hold that last picture
        // for one extra frame so a seek to the displayed endpoint can still sample it.
        process.arguments = ["-nostdin", "-v", "error", "-threads", "1", "-noaccurate_seek",
                             "-ss", String(time), "-i", media.path, "-map", stream, "-frames:v", "1",
                             "-vf", "tpad=stop_mode=clone:stop=1,fps=1000:start_time=0:round=up:eof_action=pass,scale=448:300:force_original_aspect_ratio=decrease",
                             "-fps_mode", "passthrough", "-q:v", "5", "-y", file.path]
        process.standardOutput = FileHandle.nullDevice; process.standardError = FileHandle.nullDevice
        guard job.run(process) else { return nil }
        let timeout = DispatchWorkItem { [weak process] in
            if let process { ChildProcess.stop(process) }
        }
        DispatchQueue.global().asyncAfter(deadline: .now() + 4, execute: timeout)
        process.waitUntilExit(); timeout.cancel()
        guard !job.isCancelled else { return nil }
        guard process.terminationStatus == 0, let data = try? Data(contentsOf: file), !data.isEmpty else {
            failures.setObject(key, forKey: key)
            return nil
        }
        cache.setObject(data as NSData, forKey: key, cost: data.count)
        return data
    }

    /// One request's process, so cancelling the task stops its ffmpeg.
    private final class Job: @unchecked Sendable {
        private let lock = NSLock()
        private var cancelled = false
        private var process: Process?

        var isCancelled: Bool { lock.lock(); defer { lock.unlock() }; return cancelled }

        func run(_ process: Process) -> Bool {
            lock.lock(); defer { lock.unlock() }
            guard !cancelled else { return false }
            do { try process.run() } catch { return false }
            self.process = process
            return true
        }

        func cancel() {
            lock.lock(); defer { lock.unlock() }
            cancelled = true
            if let process { ChildProcess.stop(process) }
        }
    }
}
