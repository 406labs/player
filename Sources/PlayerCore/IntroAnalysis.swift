import Foundation
import Darwin

/// Serial, cancellable local decoding. Completion is delivered on the main queue.
public final class IntroAnalysis {
    public struct Request {
        public let media: URL
        public let stream: Int
        public let audioOrdinal: Int
        public let audioTrackCount: Int
        public let captureOnly: Bool
        public let language: String?
        public let trackKey: String
        public let duration: Double
        public let kind: EpisodeSegmentKind
        public init(media: URL, stream: Int, audioOrdinal: Int, language: String?, trackKey: String, duration: Double, kind: EpisodeSegmentKind = .intro, audioTrackCount: Int = 1, captureOnly: Bool = false) {
            self.media = media; self.stream = stream; self.audioOrdinal = audioOrdinal; self.language = language
            self.trackKey = trackKey; self.duration = duration; self.kind = kind
            self.audioTrackCount = audioTrackCount; self.captureOnly = captureOnly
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
        guard let queue = try? FolderQueue(current: media) else { return [] }
        let episode = IntroEpisode(filename: media.lastPathComponent)
        func rank(_ url: URL) -> Int {
            guard let episode, let other = IntroEpisode(filename: url.lastPathComponent), other.group == episode.group else { return Int.max }
            return abs(other.number - episode.number)
        }
        return queue.files.filter { $0 != media.standardizedFileURL && isVideo($0) }.sorted {
            let a = rank($0), b = rank($1)
            return a == b ? $0.path < $1.path : a < b
        }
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
        let episode = IntroEpisode(filename: request.media.lastPathComponent)
        if store.override(for: identity, kind: request.kind)?.source == .dismissed {
            return Result(interval: nil, message: "This segment was dismissed.")
        }
        var seen: Set<URL> = [request.media.standardizedFileURL.resolvingSymlinksInPath()]
        let references = Self.candidates(for: request.media)
            .map { $0.standardizedFileURL.resolvingSymlinksInPath() }
            .filter { seen.insert($0).inserted }
        var liveFiles: [String: IntroMediaIdentity] = [identity.path: identity]
        for url in references {
            if let media = IntroMediaIdentity(url: url) {
                liveFiles[media.path] = media
            }
        }
        guard Self.executable("ffmpeg") != nil, Self.executable("ffprobe") != nil, Self.executable("fpcalc") != nil else {
            if !request.captureOnly, let saved = store.detection(for: identity, track: request.trackKey, kind: request.kind),
               let interval = saved.interval, interval.isValid(duration: request.duration) {
                return Result(interval: interval, message: "\(request.kind.title) found in the cache.")
            }
            return Result(interval: nil, message: "Audio detection needs FFmpeg and Chromaprint. Chapter detection remains available.")
        }
        do {
            let deadline = Date().addingTimeInterval(120)
            let start = request.kind.scanStart(duration: request.duration)
            let primary = try fingerprint(identity, stream: request.stream, kind: request.kind, duration: request.duration, token: token, deadline: deadline)
            let observation = IntroFingerprintSnapshot(episode: episode, kind: request.kind, identity: identity, stream: request.stream,
                audioOrdinal: request.audioOrdinal, audioTrackCount: request.audioTrackCount, language: request.language,
                duration: request.duration, words: primary)
            let library = store.library
            // Keep observations even when there is no match yet. Later standalone
            // releases can establish a new theme without the earlier files.
            guard current(token), identity.isCurrent else { throw Failure.cancelled }
            try? store.saveObservation(observation)
            if request.captureOnly { return Result(interval: nil, message: "Episode fingerprint retained.") }
            var matches: [[IntroInterval]] = [], evidence: [IntroFingerprintSnapshot] = []
            var usedSources: Set<String> = [identity.path]
            var usedFingerprints: Set<String> = [observation.fingerprintID]
            func consider(_ snapshot: IntroFingerprintSnapshot) throws -> Result? {
                guard current(token), Date() < deadline else { throw Failure.cancelled }
                guard !usedSources.contains(snapshot.identity.path), usedFingerprints.insert(snapshot.fingerprintID).inserted else { return nil }
                guard !([observation] + evidence).contains(where: { IntroDetection.sameRecording($0.words, snapshot.words) }) else { return nil }
                library.markUsed(snapshot)
                let endTimes = request.kind == .outro ? (request.duration - start,
                    snapshot.duration - request.kind.scanStart(duration: snapshot.duration)) : nil
                let found = IntroDetection.matches(primary, snapshot.words, kind: request.kind, endTimes: endTimes)
                    .map { IntroInterval(start: $0.start + start, end: min(request.duration, $0.end + start)) }
                guard !found.isEmpty else { return nil }
                usedSources.insert(snapshot.identity.path); matches.append(found); evidence.append(snapshot)
                var strongInterval: IntroInterval?
                if let pair = IntroDetection.strongPair(primary, snapshot.words, kind: request.kind, endTimes: endTimes),
                   request.kind == .outro || pair.reference.start < snapshot.duration / 2 {
                    let interval = IntroInterval(start: pair.primary.start + start, end: min(request.duration, pair.primary.end + start))
                    if matches.flatMap({ $0 }).allSatisfy({ abs($0.start - interval.start) <= 3 && abs($0.end - interval.end) <= 3 }) {
                        strongInterval = interval
                    }
                }
                guard let interval = strongInterval ?? IntroDetection.consensus(matches), interval.isValid(duration: request.duration),
                      (request.kind == .intro ? interval.start < request.duration / 2 : interval.start >= start) else { return nil }
                guard current(token), identity.isCurrent else { throw Failure.cancelled }
                let supporting = zip(matches, evidence).compactMap { ranges, snapshot in
                    ranges.contains { abs($0.start - interval.start) <= 3 && abs($0.end - interval.end) <= 3 } ? snapshot : nil
                }
                do { try store.saveDetection(IntroRecord(interval: interval, source: .audio, references: supporting.map(\.identity),
                                                         strongPair: strongInterval != nil ? true : nil), for: identity,
                                             track: request.trackKey, kind: request.kind) }
                catch { return Result(interval: interval, message: "\(request.kind.title) found, but it could not be cached for next time.") }
                return Result(interval: interval, message: "\(request.kind.title) found by audio matching.")
            }
            for snapshot in library.references(for: episode, kind: request.kind) {
                guard current(token) else { throw Failure.cancelled }
                guard Date() < deadline else { break }
                // A replacement visible in the current folder supersedes its old
                // observation. Missing/disconnected sources remain usable.
                if let live = liveFiles[snapshot.identity.path], live != snapshot.identity {
                    library.remove(snapshot); continue
                }
                guard store.override(for: snapshot.identity, kind: request.kind)?.source != .dismissed,
                      snapshot.accepts(language: request.language, ordinal: request.audioOrdinal) else { continue }
                if let result = try consider(snapshot) { return result }
            }
            for url in references {
                guard current(token) else { throw Failure.cancelled }
                guard Date() < deadline else { break }
                guard let reference = IntroMediaIdentity(url: url), !usedSources.contains(reference.path),
                      store.override(for: reference, kind: request.kind)?.source != .dismissed else { continue }
                do {
                    let metadata = try referenceStream(url, request: request, token: token, deadline: deadline)
                    guard let duration = metadata.duration, duration.isFinite, duration > 0 else { continue }
                    let words = try fingerprint(reference, stream: metadata.stream, kind: request.kind, duration: duration, token: token, deadline: deadline)
                    let snapshot = IntroFingerprintSnapshot(episode: IntroEpisode(filename: url.lastPathComponent), kind: request.kind, identity: reference, stream: metadata.stream,
                        audioOrdinal: metadata.ordinal, audioTrackCount: metadata.count, language: metadata.language, duration: duration, words: words)
                    guard current(token), reference.isCurrent else { throw Failure.cancelled }
                    try? store.saveObservation(snapshot)
                    if let result = try consider(snapshot) { return result }
                } catch Failure.cancelled { throw Failure.cancelled }
                catch { continue }
            }
            return Result(interval: nil, message: "No confident \(request.kind.rawValue) match.")
        } catch Failure.cancelled { return Result(interval: nil, message: "Analysis cancelled.") }
        catch { return Result(interval: nil, message: "Could not analyze this audio.") }
    }
    private func referenceStream(_ url: URL, request: Request, token: UUID, deadline: Date) throws -> (stream: Int, duration: Double?, language: String?, ordinal: Int, count: Int) {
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
        func selected(_ stream: Probe.Stream) -> (stream: Int, duration: Double?, language: String?, ordinal: Int, count: Int) {
            (stream.index, duration, stream.tags?["language"], streams.firstIndex(where: { $0.index == stream.index }) ?? 0, streams.count)
        }
        if let language = request.language, !["", "und"].contains(language) {
            let matching = streams.filter { $0.tags?["language"] == language }
            if matching.count == 1 { return selected(matching[0]) }
            // Multiple same-language tracks may include commentary; retain ordinal only if it agrees.
            if streams.indices.contains(request.audioOrdinal), streams[request.audioOrdinal].tags?["language"] == language {
                return selected(streams[request.audioOrdinal])
            }
            // Releases often omit language metadata. A single untagged track
            // has no competing audio choice; fingerprint agreement still has
            // to confirm the segment. Never substitute a known other language.
            if streams.count == 1 {
                let tag = streams[0].tags?["language"]?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() ?? ""
                if ["", "und", "unknown"].contains(tag) { return selected(streams[0]) }
            }
            throw Failure.unavailable
        }
        guard streams.indices.contains(request.audioOrdinal) else { throw Failure.unavailable }
        return selected(streams[request.audioOrdinal])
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
