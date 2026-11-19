import Foundation
import Darwin

/// Serial, cancellable local decoding. Completion is delivered on the main queue.
public final class IntroAnalysis {
    public struct Request {
        public let media: URL
        public let stream: Int
        public let audioOrdinal: Int
        public let language: String?
        public let trackKey: String
        public let duration: Double
        public let kind: EpisodeSegmentKind
        public init(media: URL, stream: Int, audioOrdinal: Int, language: String?, trackKey: String, duration: Double, kind: EpisodeSegmentKind = .intro) {
            self.media = media; self.stream = stream; self.audioOrdinal = audioOrdinal; self.language = language
            self.trackKey = trackKey; self.duration = duration; self.kind = kind
        }
    }
    public struct Result {
        public let interval: IntroInterval?
        public let message: String
    }
    private static let queue = DispatchQueue(label: "player.episode-segment-analysis", qos: .utility)
    private let lock = NSLock()
    private var generation = UUID()
    private var process: Process?
    private let store: IntroStore
    public init(store: IntroStore = IntroStore()) { self.store = store }
    deinit { cancel() }
    public func cancel() {
        lock.lock(); defer { lock.unlock() }
        generation = UUID()
        if let process, process.isRunning { process.terminate() }
    }
    private func current(_ token: UUID) -> Bool {
        lock.lock(); defer { lock.unlock() }; return generation == token
    }
    private enum Failure: Error { case cancelled, unavailable, decoding }
    public static func executable(_ name: String) -> String? {
        ["/opt/homebrew/bin/", "/usr/local/bin/"].map { $0 + name }.first { FileManager.default.isExecutableFile(atPath: $0) }
    }
    public static func candidates(for media: URL) -> [URL] {
        guard let episode = IntroEpisode(filename: media.lastPathComponent), let queue = try? FolderQueue(current: media) else { return [] }
        let candidates = queue.files.compactMap { url -> (url: URL, episode: Int, distance: Int)? in
            guard url != media.standardizedFileURL, isVideo(url), let other = IntroEpisode(filename: url.lastPathComponent),
                  other.group == episode.group, other.number != episode.number else { return nil }
            return (url, other.number, abs(other.number - episode.number))
        }.sorted { $0.distance == $1.distance ? $0.url.path < $1.url.path : $0.distance < $1.distance }
        var result: [URL] = [], episodes: Set<Int> = []
        for item in candidates where episodes.insert(item.episode).inserted {
            result.append(item.url)
        }
        return result
    }
    public static func isVideo(_ url: URL) -> Bool {
        ["mkv", "mp4", "m4v", "mov", "avi", "webm", "mpg", "mpeg", "ts", "m2ts", "wmv", "flv", "ogv"].contains(url.pathExtension.lowercased())
    }
    public func analyze(_ request: Request, completion: @escaping (Result) -> Void) {
        cancel()
        lock.lock(); let token = generation; lock.unlock()
        Self.queue.async { [weak self] in
            guard let self, self.current(token) else { return }
            let result = self.perform(request, token: token)
            DispatchQueue.main.async { [weak self] in
                guard let self, self.current(token) else { return }
                completion(result)
            }
        }
    }
    private func perform(_ request: Request, token: UUID) -> Result {
        guard request.duration.isFinite, request.duration > 0 else { return Result(interval: nil, message: "Duration is unavailable.") }
        guard let identity = IntroMediaIdentity(url: request.media) else { return Result(interval: nil, message: "This file cannot be analyzed.") }
        if let saved = store.detection(for: identity, track: request.trackKey, kind: request.kind),
           let interval = saved.interval, interval.isValid(duration: request.duration) {
            return Result(interval: interval, message: "\(request.kind.title) found by audio matching.")
        }
        var seen: Set<URL> = [request.media.standardizedFileURL.resolvingSymlinksInPath()]
        let references = Self.candidates(for: request.media)
            .map { $0.standardizedFileURL.resolvingSymlinksInPath() }
            .filter { seen.insert($0).inserted }
        guard references.count >= 2 else { return Result(interval: nil, message: "Not enough episodes for automatic \(request.kind.rawValue) detection.") }
        guard Self.executable("ffmpeg") != nil, Self.executable("ffprobe") != nil, Self.executable("fpcalc") != nil else {
            return Result(interval: nil, message: "Audio detection needs FFmpeg and Chromaprint. Chapter detection remains available.")
        }
        do {
            // Search progressively, with one decoder at a time and a total time
            // budget so a large season or damaged file cannot scan indefinitely.
            let deadline = Date().addingTimeInterval(120)
            let start = request.kind.scanStart(duration: request.duration)
            let primary = try fingerprint(identity, stream: request.stream, kind: request.kind, duration: request.duration, token: token, deadline: deadline)
            var matches: [[IntroInterval]] = [], evidence: [IntroMediaIdentity] = []
            for url in references {
                guard current(token) else { throw Failure.cancelled }
                guard Date() < deadline else { break }
                guard let reference = IntroMediaIdentity(url: url) else { continue }
                do {
                    let metadata = try referenceStream(url, request: request, token: token, deadline: deadline)
                    let referenceDuration = metadata.duration ?? 0
                    guard request.kind == .intro || referenceDuration > 0 else { continue }
                    let words = try fingerprint(reference, stream: metadata.stream, kind: request.kind, duration: referenceDuration, token: token, deadline: deadline)
                    let endTimes = request.kind == .outro ? (request.duration - start, referenceDuration - request.kind.scanStart(duration: referenceDuration)) : nil
                    let found = IntroDetection.matches(primary, words, kind: request.kind, endTimes: endTimes)
                        .map { IntroInterval(start: $0.start + start, end: min(request.duration, $0.end + start)) }
                    guard !found.isEmpty else { continue }
                    matches.append(found); evidence.append(reference)
                    guard let interval = IntroDetection.consensus(matches), interval.isValid(duration: request.duration),
                          (request.kind == .intro ? interval.start < request.duration / 2 : interval.start >= start) else { continue }
                    guard current(token), identity.isCurrent, evidence.allSatisfy(\.isCurrent) else { throw Failure.cancelled }
                    // Cache only the episodes that actually support this range.
                    let supporting = zip(matches, evidence).compactMap { ranges, identity in
                        ranges.contains { abs($0.start - interval.start) <= 3 && abs($0.end - interval.end) <= 3 } ? identity : nil
                    }
                    do { try store.saveDetection(IntroRecord(interval: interval, source: .audio, references: supporting), for: identity, track: request.trackKey, kind: request.kind) }
                    catch { return Result(interval: interval, message: "\(request.kind.title) found, but it could not be cached for next time.") }
                    return Result(interval: interval, message: "\(request.kind.title) found by audio matching.")
                } catch Failure.cancelled { throw Failure.cancelled }
                catch { continue }
            }
            return Result(interval: nil, message: "No confident \(request.kind.rawValue) match.")
        } catch Failure.cancelled { return Result(interval: nil, message: "Analysis cancelled.") }
        catch { return Result(interval: nil, message: "Could not analyze this audio.") }
    }
    private func referenceStream(_ url: URL, request: Request, token: UUID, deadline: Date) throws -> (stream: Int, duration: Double?) {
        struct Probe: Decodable {
            struct Stream: Decodable { let index: Int; let tags: [String: String]? }
            struct Format: Decodable { let duration: String? }
            let streams: [Stream]
            let format: Format?
        }
        let data = try run("ffprobe", ["-v", "error", "-select_streams", "a", "-show_entries", "stream=index:stream_tags=language:format=duration", "-of", "json", url.path], token: token, deadline: deadline)
        let probe = try JSONDecoder().decode(Probe.self, from: data)
        let streams = probe.streams
        let duration = probe.format?.duration.flatMap(Double.init)
        if let language = request.language, !["", "und"].contains(language) {
            let matching = streams.filter { $0.tags?["language"] == language }
            if matching.count == 1 { return (matching[0].index, duration) }
            // Multiple same-language tracks may include commentary; retain ordinal only if it agrees.
            if streams.indices.contains(request.audioOrdinal), streams[request.audioOrdinal].tags?["language"] == language {
                return (streams[request.audioOrdinal].index, duration)
            }
            throw Failure.unavailable
        }
        guard streams.indices.contains(request.audioOrdinal) else { throw Failure.unavailable }
        return (streams[request.audioOrdinal].index, duration)
    }
    private func fingerprint(_ identity: IntroMediaIdentity, stream: Int, kind: EpisodeSegmentKind, duration: Double, token: UUID, deadline: Date) throws -> [UInt32] {
        guard current(token), identity.isCurrent else { throw Failure.cancelled }
        let start = kind.scanStart(duration: duration)
        if let words = store.fingerprint(for: identity, stream: stream, kind: kind, start: start) { return words }
        let pcm = FileManager.default.temporaryDirectory.appendingPathComponent("player-intro-\(UUID().uuidString).wav")
        defer { try? FileManager.default.removeItem(at: pcm) }
        _ = try run("ffmpeg", ["-nostdin", "-v", "error", "-threads", "1", "-ss", String(start), "-i", identity.path, "-t", String(kind.scanSeconds), "-map", "0:\(stream)",
                              "-vn", "-ac", "1", "-ar", "11025", "-c:a", "pcm_s16le", "-y", pcm.path], token: token, deadline: deadline)
        struct Fingerprint: Decodable { let fingerprint: [UInt32] }
        let data = try run("fpcalc", ["-algorithm", "2", "-raw", "-json", "-length", String(kind.scanSeconds), pcm.path], token: token, deadline: deadline)
        let words = try JSONDecoder().decode(Fingerprint.self, from: data).fingerprint
        guard !words.isEmpty, current(token), identity.isCurrent else { throw Failure.cancelled }
        try? store.saveFingerprint(words, for: identity, stream: stream, kind: kind, start: start)
        return words
    }
    private func run(_ executable: String, _ arguments: [String], token: UUID, deadline: Date) throws -> Data {
        guard Date() < deadline else { throw Failure.unavailable }
        guard let path = Self.executable(executable) else { throw Failure.unavailable }
        let output = FileManager.default.temporaryDirectory.appendingPathComponent("player-intro-output-\(UUID().uuidString)")
        FileManager.default.createFile(atPath: output.path, contents: nil)
        defer { try? FileManager.default.removeItem(at: output) }
        let handle = try FileHandle(forWritingTo: output)
        defer { try? handle.close() }
        let job = Process(); job.executableURL = URL(fileURLWithPath: path); job.arguments = arguments
        job.standardOutput = handle; job.standardError = FileHandle.nullDevice; job.standardInput = FileHandle.nullDevice
        lock.lock()
        guard generation == token else { lock.unlock(); throw Failure.cancelled }
        do { try job.run(); process = job; lock.unlock() }
        catch { lock.unlock(); throw error }
        let deadline = min(deadline, Date().addingTimeInterval(90))
        var stoppedAt: Date?
        while job.isRunning {
            if !current(token) || Date() > deadline {
                if let stoppedAt {
                    if Date().timeIntervalSince(stoppedAt) > 1 { kill(job.processIdentifier, SIGKILL) }
                } else { job.terminate(); stoppedAt = Date() }
            }
            Thread.sleep(forTimeInterval: 0.05)
        }
        job.waitUntilExit()
        lock.lock(); if process === job { process = nil }; lock.unlock()
        guard current(token) else { throw Failure.cancelled }
        guard job.terminationStatus == 0 else { throw Failure.decoding }
        return try Data(contentsOf: output)
    }
}
