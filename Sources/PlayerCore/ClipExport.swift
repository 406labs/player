import Foundation

public enum ClipExportMode: String, CaseIterable, Identifiable, Sendable {
    case joined, video, audio, separate
    public var id: String { rawValue }
    public var title: String {
        switch self {
        case .joined: return "Video + audio · one file"
        case .video: return "Video only"
        case .audio: return "Audio only"
        case .separate: return "Video and audio · separate files"
        }
    }
    public var includesVideo: Bool { self != .audio }
    public var includesAudio: Bool { self != .video }
}

public struct ClipExportSource: Sendable {
    public let media: URL
    public let duration: Double
    public let videoStream: Int?
    public let audioStream: Int?
    public let audioFile: URL?

    public init(media: URL, duration: Double, videoStream: Int?, audioStream: Int?, audioFile: URL? = nil) {
        self.media = media; self.duration = duration; self.videoStream = videoStream
        self.audioStream = audioStream; self.audioFile = audioFile
    }
    public var modes: [ClipExportMode] {
        ClipExportMode.allCases.filter { (!$0.includesVideo || videoStream != nil) && (!$0.includesAudio || audioStream != nil) }
    }
}

public struct ClipExportSubtitle: Sendable {
    public let file: URL
    public let stream: Int?
    public let codec: String
    public let sync: SubtitleSync
    public init(file: URL, stream: Int?, codec: String, sync: SubtitleSync = SubtitleSync()) {
        self.file = file; self.stream = stream; self.codec = codec; self.sync = sync
    }
    public static func supports(codec: String) -> Bool {
        ["srt", "subrip", "vtt", "webvtt", "ass", "ssa", "mov_text", "text", "ttml", "sami",
         "microdvd", "subviewer", "subviewer1", "mpl2", "jacosub", "pjs", "realtext", "stl", "vplayer"].contains(codec.lowercased())
    }
    /// Read from the beginning so a line spanning the cut is not discarded by seeking.
    func scanEnd(for end: Double) -> Double {
        var offset = 0.0, minimum = 0.0
        for shift in sync.shifts.sorted(by: { $0.start < $1.start }) {
            offset += shift.offset; minimum = min(minimum, offset)
        }
        return max(0.001, (end - sync.offset - minimum) / sync.rate + 0.001)
    }
    public func clippedSRT(_ cues: [SubtitleCue], start: Double, end: Double) -> String {
        let clipped = cues.compactMap { cue -> SubtitleCue? in
            let lower = max(start, sync.videoTime(for: cue.start))
            let upper = min(end, sync.videoTime(for: cue.end, cueStart: cue.start))
            guard upper > lower else { return nil }
            return SubtitleCue(id: cue.id, start: lower - start, end: upper - start, text: cue.text)
        }.sorted { $0.start < $1.start }
        return Subtitles.exportSRT(clipped, sync: SubtitleSync())
    }
}

public struct ClipExportRequest: Sendable {
    public let source: ClipExportSource
    public let start: Double
    public let end: Double
    public let mode: ClipExportMode
    public let directory: URL
    public let name: String
    public let subtitle: ClipExportSubtitle?

    public init(source: ClipExportSource, start: Double, end: Double, mode: ClipExportMode, directory: URL, name: String,
                subtitle: ClipExportSubtitle? = nil) throws {
        guard source.media.isFileURL, directory.isFileURL, source.audioFile?.isFileURL != false else {
            throw ClipExportError.invalid("Choose local source and destination files.")
        }
        guard start.isFinite, end.isFinite, source.duration.isFinite, start >= 0,
              end > start, end <= source.duration else {
            throw ClipExportError.invalid("The end must be after the start and within the file’s duration.")
        }
        guard source.modes.contains(mode), source.videoStream.map({ $0 >= 0 }) != false,
              source.audioStream.map({ $0 >= 0 }) != false else {
            throw ClipExportError.invalid("The selected output needs a video or audio track that this file does not have.")
        }
        if let subtitle {
            guard subtitle.file.isFileURL, subtitle.stream.map({ $0 >= 0 }) != false,
                  ClipExportSubtitle.supports(codec: subtitle.codec), subtitle.sync.offset.isFinite,
                  subtitle.sync.rate.isFinite, (0.1...10).contains(subtitle.sync.rate),
                  subtitle.sync.shifts.allSatisfy({ $0.start.isFinite && $0.offset.isFinite }),
                  subtitle.scanEnd(for: end).isFinite else {
                throw ClipExportError.invalid("Choose a text subtitle track with valid timing to export as SRT.")
            }
        }
        let name = name.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !name.isEmpty, name != ".", name != "..", !name.hasPrefix("."),
              name.rangeOfCharacter(from: .controlCharacters) == nil,
              !name.contains("/"), !name.contains(":"), name.utf8.count <= 180 else {
            throw ClipExportError.invalid("Enter a shorter clip name without slashes, colons, or a leading dot.")
        }
        self.source = source; self.start = start; self.end = end; self.mode = mode
        self.directory = directory; self.name = name
        self.subtitle = subtitle
    }

    public var fileNames: [String] {
        let media: [String]
        switch mode {
        case .joined, .video: media = [name + ".mp4"]
        case .audio: media = [name + ".m4a"]
        case .separate: media = [name + ".mp4", name + ".m4a"]
        }
        return media + (subtitle == nil ? [] : [name + ".srt"])
    }

    func arguments(in staging: URL, subtitleInput: URL? = nil) -> [String] {
        var args = ["-nostdin", "-hide_banner", "-loglevel", "error", "-nostats", "-progress", "pipe:1",
                    "-filter_threads", "1", "-ss", String(start), "-i", source.media.path]
        let externalAudio = mode.includesAudio ? source.audioFile : nil
        if let externalAudio { args += ["-ss", String(start), "-i", externalAudio.path] }
        let audioInput = externalAudio == nil ? 0 : 1
        let subtitleInputIndex = externalAudio == nil ? 1 : 2
        if let subtitle { args += ["-i", (subtitleInput ?? subtitle.file).path] }
        func output(video: Bool, audio: Bool, name: String) -> [String] {
            var options = ["-t", String(end - start), "-map_metadata", "-1", "-map_chapters", "-1"]
            if video, let stream = source.videoStream {
                options += ["-map", "0:\(stream)", "-c:v", "libx264", "-preset", "fast", "-crf", "18",
                            "-threads", "2", "-vf", "scale=trunc(iw/2)*2:trunc(ih/2)*2", "-pix_fmt", "yuv420p"]
            } else { options += ["-vn"] }
            if audio, let stream = source.audioStream {
                options += ["-map", "\(audioInput):\(stream)", "-c:a", "aac", "-b:a", "192k"]
            } else { options += ["-an"] }
            return options + ["-sn", "-dn", "-movflags", "+faststart", "-n", staging.appendingPathComponent(name).path]
        }
        switch mode {
        case .joined: args += output(video: true, audio: true, name: fileNames[0])
        case .video: args += output(video: true, audio: false, name: fileNames[0])
        case .audio: args += output(video: false, audio: true, name: fileNames[0])
        case .separate:
            args += output(video: true, audio: false, name: fileNames[0])
            args += output(video: false, audio: true, name: fileNames[1])
        }
        if let subtitle {
            let map = subtitle.stream.map { "\(subtitleInputIndex):\($0)" } ?? "\(subtitleInputIndex):s:0"
            args += ["-t", String(subtitle.scanEnd(for: end)), "-map", map, "-map_metadata", "-1", "-map_chapters", "-1",
                     "-vn", "-an", "-dn", "-c:s", "srt", "-n", staging.appendingPathComponent(".subtitle-source.srt").path]
        }
        return args
    }
}

public enum ClipExportError: LocalizedError {
    case invalid(String), failed(String), cancelled
    public var errorDescription: String? {
        switch self {
        case .invalid(let message), .failed(let message): return message
        case .cancelled: return "Export cancelled."
        }
    }
}

/// One cancellable export. Callbacks run on the export queue, never the UI thread.
/// Finished outputs are published together by renaming their staging directory.
public final class ClipExportJob: @unchecked Sendable {
    private let request: ClipExportRequest
    private let executable: URL?
    private let lock = NSLock()
    private var process: Process?
    private var cancelled = false
    private var started = false
    private var finished = false

    /// `executable` runs instead of ffmpeg when given; otherwise `ffmpeg` finds the tool.
    public init(request: ClipExportRequest, executable: URL? = nil,
                ffmpeg: () -> String? = { ExternalTool.path("ffmpeg") }) {
        self.request = request
        self.executable = executable ?? ffmpeg().map { URL(fileURLWithPath: $0) }
    }

    public func cancel() {
        lock.lock(); defer { lock.unlock() }
        guard !finished else { return }
        cancelled = true
        if let process { ChildProcess.stop(process) }
    }

    public func start(progress: @escaping (Double) -> Void, completion: @escaping (Result<[URL], Error>) -> Void) {
        lock.lock()
        guard !started else { lock.unlock(); return }
        started = true
        lock.unlock()
        DispatchQueue(label: "player.clip-export", qos: .utility).async {
            let result = Result { try self.export(progress: progress) }
            self.lock.lock(); self.finished = true; self.process = nil; self.lock.unlock()
            completion(result)
        }
    }

    #if os(Linux)
    private static let missingFFmpeg = "FFmpeg is required to export clips. Install it with your package manager and try again."
    #else
    private static let missingFFmpeg = "FFmpeg is required to export clips. Install it with Homebrew and try again."
    #endif

    private func checkCancellation() throws {
        lock.lock(); let value = cancelled; lock.unlock()
        if value { throw ClipExportError.cancelled }
    }

    private func export(progress: (Double) -> Void) throws -> [URL] {
        try checkCancellation()
        guard let executable else { throw ClipExportError.failed(Self.missingFFmpeg) }
        let manager = FileManager.default
        let staging = request.directory.appendingPathComponent(".player-clip-\(UUID().uuidString)", isDirectory: true)
        try manager.createDirectory(at: staging, withIntermediateDirectories: false)
        defer { try? manager.removeItem(at: staging) }
        let logURL = staging.appendingPathComponent("export.log")
        var normalizedSubtitle: URL?
        if let subtitle = request.subtitle, subtitle.stream == nil,
           ["srt", "vtt"].contains(subtitle.file.pathExtension.lowercased()) {
            guard let contents = Subtitles.decode(try Data(contentsOf: subtitle.file)) else {
                throw ClipExportError.failed("Could not read the subtitle file.")
            }
            let file = staging.appendingPathComponent(".subtitle-input." + subtitle.file.pathExtension.lowercased())
            try contents.write(to: file, atomically: true, encoding: .utf8)
            normalizedSubtitle = file
        }
        guard manager.createFile(atPath: logURL.path, contents: nil) else { throw ClipExportError.failed("Could not write to the export folder.") }
        let log = try FileHandle(forWritingTo: logURL)
        defer { try? log.close() }
        let output = Pipe(), job = Process()
        job.executableURL = executable
        job.arguments = request.arguments(in: staging, subtitleInput: normalizedSubtitle)
        job.standardInput = FileHandle.nullDevice
        job.standardOutput = output; job.standardError = log
        lock.lock()
        guard !cancelled else { lock.unlock(); throw ClipExportError.cancelled }
        process = job
        do { try job.run() } catch { process = nil; lock.unlock(); throw error }
        lock.unlock()
        var pending = "", lastProgress = 0.0
        while true {
            let data = output.fileHandleForReading.availableData
            if data.isEmpty { break }
            pending += String(decoding: data, as: UTF8.self)
            while let newline = pending.firstIndex(of: "\n") {
                let line = String(pending[..<newline]); pending.removeSubrange(...newline)
                if line.hasPrefix("out_time_us="), let microseconds = Double(line.dropFirst(12)) {
                    let span = max(request.end - request.start, request.subtitle?.scanEnd(for: request.end) ?? 0)
                    let value = min(0.99, max(0, microseconds / 1_000_000 / span))
                    if value > lastProgress { lastProgress = value; progress(value) }
                }
            }
        }
        job.waitUntilExit()
        try? output.fileHandleForReading.close()
        lock.lock(); process = nil; lock.unlock()
        try checkCancellation()
        guard job.terminationStatus == 0 else {
            let reader = try? FileHandle(forReadingFrom: logURL)
            defer { try? reader?.close() }
            let size = (try? reader?.seekToEnd()) ?? 0
            try? reader?.seek(toOffset: size > 2000 ? size - 2000 : 0)
            let details = String(decoding: (try? reader?.readToEnd()) ?? Data(), as: UTF8.self)
            throw ClipExportError.failed("Could not export the clip. \(details)")
        }
        if let subtitle = request.subtitle {
            let extracted = staging.appendingPathComponent(".subtitle-source.srt")
            let contents = try String(contentsOf: extracted, encoding: .utf8)
            let srt = subtitle.clippedSRT(Subtitles.parse(contents), start: request.start, end: request.end)
            try srt.write(to: staging.appendingPathComponent(request.name + ".srt"), atomically: true, encoding: .utf8)
            try manager.removeItem(at: extracted)
            if let normalizedSubtitle { try manager.removeItem(at: normalizedSubtitle) }
        }
        try checkCancellation()
        for name in request.fileNames {
            let attributes = try manager.attributesOfItem(atPath: staging.appendingPathComponent(name).path)
            guard (attributes[.size] as? NSNumber)?.intValue ?? 0 > 0 else { throw ClipExportError.failed("The clip did not contain any exportable media.") }
        }
        try log.close(); try manager.removeItem(at: logURL)
        // Serialize final publication with cancellation; never replace an existing folder.
        lock.lock(); defer { lock.unlock() }
        guard !cancelled else { throw ClipExportError.cancelled }
        for suffix in 0..<10_000 {
            let name = request.name + (suffix == 0 ? "" : " (\(suffix + 1))")
            let destination = request.directory.appendingPathComponent(name, isDirectory: true)
            if manager.fileExists(atPath: destination.path) { continue }
            do { try manager.moveItem(at: staging, to: destination) }
            catch {
                if manager.fileExists(atPath: destination.path) { continue }
                throw error
            }
            finished = true
            return request.fileNames.map { destination.appendingPathComponent($0) }
        }
        throw ClipExportError.failed("Choose another clip name; too many exports already use this name.")
    }
}
