import Foundation
#if canImport(Darwin)
import Darwin
#elseif canImport(Glibc)
import Glibc
#endif

/// Serial, cancellable local decoding. Completion is delivered through `deliver`,
/// which runs it on the analysis queue unless the caller hops elsewhere.
public final class IntroAnalysis {
    public struct Request {
        public let media: URL
        public let stream: Int
        public let audioOrdinal: Int
        public let audioTrackCount: Int
        public let language: String?
        public let trackKey: String
        public let duration: Double
        public let kind: EpisodeSegmentKind
        public init(media: URL, stream: Int, audioOrdinal: Int, language: String?, trackKey: String, duration: Double, kind: EpisodeSegmentKind = .intro, audioTrackCount: Int = 1) {
            self.media = media; self.stream = stream; self.audioOrdinal = audioOrdinal; self.language = language
            self.trackKey = trackKey; self.duration = duration; self.kind = kind
            self.audioTrackCount = audioTrackCount
        }
    }
    public struct Result {
        public let interval: IntroInterval?
        public let message: String
        package let skipInterval: IntroInterval?
        public var skipOfferStart: Double? { skipInterval?.start }
        fileprivate init(_ timing: IntroSkipTiming? = nil, message: String) {
            interval = timing?.interval
            skipInterval = timing.map { IntroInterval(start: $0.offerStart, end: $0.interval.end) }
            self.message = message
        }
    }
    private static let queue = DispatchQueue(label: "player.episode-segment-analysis", qos: .utility)
    private let lock = NSLock()
    private var generation = UUID()
    private var process: Process?
    private let store: IntroStore
    private let deliver: (@escaping () -> Void) -> Void
    public init(store: IntroStore = IntroStore(), deliver: @escaping (@escaping () -> Void) -> Void = { $0() }) {
        self.store = store; self.deliver = deliver
    }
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
        ExternalTool.path(name)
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
            self.deliver { [weak self] in
                guard let self, self.current(token) else { return }
                completion(result)
            }
        }
    }
    private func perform(_ request: Request, token: UUID) -> Result {
        guard request.duration.isFinite, request.duration > 0 else { return Result(message: "Duration is unavailable.") }
        guard let identity = IntroMediaIdentity(url: request.media) else { return Result(message: "This file cannot be analyzed.") }
        let episode = IntroEpisode(filename: request.media.lastPathComponent)
        if store.override(for: identity, kind: request.kind)?.source == .dismissed {
            return Result(message: "This segment was dismissed.")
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
        // Migrate retained windows on the analysis queue; no source audio is decoded.
        let maintenanceDeadline = Date().addingTimeInterval(20)
        _ = store.compactStoredFingerprints { self.current(token) && Date() < maintenanceDeadline }
        guard current(token) else { return Result(message: "Analysis cancelled.") }
        if let known = store.knownCompactMatch(identity: identity, stream: request.stream, kind: request.kind,
                                               language: request.language, ordinal: request.audioOrdinal, liveFiles: liveFiles) {
            return Result(known, message: "\(request.kind.title) found in the cache.")
        }
        guard Self.executable("ffmpeg") != nil, Self.executable("ffprobe") != nil, Self.executable("fpcalc") != nil else {
            if let saved = store.detection(for: identity, track: request.trackKey, kind: request.kind),
               let timing = saved.skipTiming(for: request.kind), timing.interval.isValid(duration: request.duration) {
                return Result(timing, message: "\(request.kind.title) found in the cache.")
            }
            return Result(message: "Intro and outro detection needs FFmpeg and Chromaprint.")
        }
        do {
            let deadline = Date().addingTimeInterval(120)
            let primary = try fingerprint(identity, stream: request.stream, kind: request.kind, duration: request.duration, token: token, deadline: deadline)
            let observation = IntroFingerprintSnapshot(episode: episode, kind: request.kind, identity: identity, stream: request.stream,
                audioOrdinal: request.audioOrdinal, audioTrackCount: request.audioTrackCount, language: request.language,
                duration: request.duration, words: primary)
            let library = store.library
            // Keep observations even when there is no match yet. Later standalone
            // releases can establish a new theme without the earlier files.
            guard current(token), identity.isCurrent else { throw Failure.cancelled }
            let templates = store.usableTemplates(kind: observation.kind, liveFiles: liveFiles)
            if let (template, interval) = store.compactMatch(observation, templates: templates) {
                let reference = template.members.first {
                    $0.identity != identity && liveFiles[$0.identity.path] == $0.identity
                } ?? template.representative
                let visual = try visualTiming(observation, interval: interval, reference: reference.identity,
                                              referenceInterval: reference.interval, token: token, deadline: deadline)
                let checked = observation.kind == .intro && interval.length < IntroDetection.shortOpening.lowerBound
                    ? Set(templates.filter { $0.extendsOpening(in: template) }.map(\.id)) : nil
                try? store.attach(observation, interval: interval, to: template, playbackInterval: visual, checkedLongerTemplates: checked)
                let references = template.members.prefix(template.requiredEvidence).map(\.identity).filter { $0 != identity }
                let timing = IntroSkipTiming(interval: visual ?? interval, fingerprintStart: interval.start, kind: request.kind)
                try? store.saveDetection(.init(interval: timing.interval, source: .audio, references: references,
                                               strongPair: references.count == 1 ? true : nil, fingerprintStart: interval.start),
                                         for: identity, track: request.trackKey, kind: request.kind)
                return Result(timing, message: "\(request.kind.title) found by a shared fingerprint.")
            }
            try? store.saveObservation(observation)
            var consensus = IntroFingerprintConsensus(observation)
            func consider(_ snapshot: IntroFingerprintSnapshot) throws -> Result? {
                guard current(token), Date() < deadline else { throw Failure.cancelled }
                guard let confirmed = consensus.consider(snapshot) else { return nil }
                guard current(token), identity.isCurrent else { throw Failure.cancelled }
                var visual: IntroInterval?
                if let reference = confirmed.supporting.first,
                   let range = confirmed.referenceIntervals[reference.identity.path] {
                    visual = try visualTiming(observation, interval: confirmed.interval, reference: reference.identity,
                                              referenceInterval: range, token: token, deadline: deadline)
                }
                let timing = IntroSkipTiming(interval: visual ?? confirmed.interval, fingerprintStart: confirmed.interval.start, kind: request.kind)
                for source in confirmed.supporting { library.markUsed(source) }
                do {
                    try store.saveDetection(IntroRecord(interval: timing.interval, source: .audio,
                        references: confirmed.supporting.map(\.identity), strongPair: confirmed.strongPair ? true : nil,
                        fingerprintStart: confirmed.interval.start),
                        for: identity, track: request.trackKey, kind: request.kind)
                    _ = try store.compact(observation, confirmation: confirmed, playbackInterval: visual,
                                          shouldContinue: { self.current(token) && Date() < deadline })
                } catch { return Result(timing, message: "\(request.kind.title) found, but it could not be cached for next time.") }
                return Result(timing, message: "\(request.kind.title) found by audio matching.")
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
                guard let reference = IntroMediaIdentity(url: url), !consensus.usedSources.contains(reference.path),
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
            return Result(message: "No confident \(request.kind.rawValue) match.")
        } catch Failure.cancelled { return Result(message: "Analysis cancelled.") }
        catch { return Result(message: "Could not analyze this audio.") }
    }
    private func visualTiming(_ episode: IntroFingerprintSnapshot, interval: IntroInterval, reference: IntroMediaIdentity,
                              referenceInterval: IntroInterval, token: UUID, deadline: Date) throws -> IntroInterval? {
        guard episode.kind == .intro, IntroDetection.shortOpening.contains(interval.length),
              reference != episode.identity, reference.isCurrent else { return nil }
        let videoDeadline = min(deadline, Date().addingTimeInterval(5))
        func frames(_ file: IntroMediaIdentity, around time: Double) throws -> Data {
            let start = time - Double(IntroVideoBoundary.radius)
            guard start >= 0 else { throw Failure.unavailable }
            return try run("ffmpeg", ["-nostdin", "-v", "error", "-threads", "1", "-ss", String(start), "-i", file.path,
                "-map", "0:V:0", "-t", String(2 * IntroVideoBoundary.radius), "-vf",
                "fps=\(IntroVideoBoundary.rate),scale=24:16:flags=area,format=gray", "-threads", "1", "-f", "rawvideo", "-"],
                token: token, deadline: videoDeadline)
        }
        func correction(_ time: Double, _ other: Double, atStart: Bool) -> Double {
            guard let a = try? frames(episode.identity, around: time), let b = try? frames(reference, around: other)
            else { return 0 }
            return IntroVideoBoundary.correction(target: a, reference: b, atStart: atStart) ?? 0
        }
        let refined = IntroInterval(start: interval.start + correction(interval.start, referenceInterval.start, atStart: true),
                                    end: interval.end + correction(interval.end, referenceInterval.end, atStart: false))
        guard current(token), episode.identity.isCurrent else { throw Failure.cancelled }
        return reference.isCurrent && refined != interval && refined.isValid(duration: episode.duration) ? refined : nil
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
        func language(of stream: Probe.Stream) -> String {
            IntroFingerprintSnapshot.matchingLanguage(stream.tags?["language"])
        }
        let requested = IntroFingerprintSnapshot.matchingLanguage(request.language)
        if !requested.isEmpty {
            let matching = streams.filter { language(of: $0) == requested }
            if matching.count == 1 { return selected(matching[0]) }
            // Multiple same-language tracks may include commentary; retain ordinal only if it agrees.
            if streams.indices.contains(request.audioOrdinal), language(of: streams[request.audioOrdinal]) == requested {
                return selected(streams[request.audioOrdinal])
            }
            // Releases often omit language metadata. A single untagged track
            // has no competing audio choice; fingerprint agreement still has
            // to confirm the segment. Never substitute a known other language.
            if streams.count == 1, language(of: streams[0]).isEmpty { return selected(streams[0]) }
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
