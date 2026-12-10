import Foundation
import Testing
@testable import PlayerCore

struct IntroAnalysisTests {
    @Test func cachedSkipOfferHonorsVisualCutsAndOutroTiming() throws {
        let center = IntroDetection.delay / 2 + 80 * IntroDetection.step
        let audio = IntroInterval(start: center, end: 100)
        let visual = IntroInterval(start: center - 0.875, end: 99.75)
        let track = IntroRecord(interval: visual, source: .audio, fingerprintStart: center)
        #expect(track.skipTiming(for: .intro)?.offerStart == visual.start)
        // Earlier track records have no separate fingerprint start.
        let legacyVisual = IntroRecord(interval: visual, source: .audio)
        let legacyAudio = IntroRecord(interval: audio, source: .audio)
        #expect(legacyVisual.skipTiming(for: .intro)?.offerStart == visual.start)
        let timing = try #require(legacyAudio.skipTiming(for: .intro))
        #expect(timing.offerStart == center - IntroDetection.delay / 2 && timing.interval == audio)
        #expect(legacyAudio.skipTiming(for: .outro)?.offerStart == audio.start)
    }

    @Test func overridesAndFingerprintsSurviveRelaunchAndInvalidateOnReplacement() throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let media = root.appendingPathComponent("Episode.mkv")
        try Data([1]).write(to: media)
        let identity = try #require(IntroMediaIdentity(url: media))
        let directory = root.appendingPathComponent("cache")
        let store = IntroStore(directory: directory)
        let manual = IntroRecord(interval: IntroInterval(start: 30, end: 120), source: .manual)
        try store.saveOverride(manual, for: identity)
        try store.saveFingerprint([1, 2, 3], for: identity, stream: 1)
        let relaunched = IntroStore(directory: directory)
        #expect(relaunched.override(for: identity) == manual)
        #expect(relaunched.fingerprint(for: identity, stream: 1) == [1, 2, 3])
        #expect(relaunched.fingerprint(for: identity, stream: 2) == nil)
        try relaunched.saveOverride(.init(interval: nil, source: .dismissed), for: identity)
        #expect(store.override(for: identity)?.source == .dismissed)
        try store.clearOverride(for: identity)
        #expect(store.override(for: identity) == nil)
        try Data([1, 2]).write(to: media)
        let replacement = try #require(IntroMediaIdentity(url: media))
        #expect(replacement != identity)
        #expect(!identity.isCurrent)
        #expect(store.fingerprint(for: replacement, stream: 1) == nil)
    }

    @Test func namesPrioritizeCandidatesWithoutExcludingOtherVideoFiles() throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        for name in ["Show S01E01.mkv", "Show S01E02.mp4", "Show S01E02.alt.mkv", "Show S01E03.mkv", "Other S01E04.mkv", "Show S02E04.mkv", "Show S01E05.mp3", "unlabelled download.mp4"] {
            try Data().write(to: root.appendingPathComponent(name))
        }
        let candidates = IntroAnalysis.candidates(for: root.appendingPathComponent("Show S01E01.mkv"))
        #expect(candidates.count == 6)
        #expect(candidates.prefix(3).compactMap { IntroEpisode(filename: $0.lastPathComponent)?.number } == [2, 2, 3])
        #expect(candidates.contains { $0.lastPathComponent == "unlabelled download.mp4" })
    }

    private func run(_ executable: String, _ arguments: [String]) throws {
        let process = Process(); process.executableURL = URL(fileURLWithPath: executable); process.arguments = arguments
        process.standardOutput = FileHandle.nullDevice; process.standardError = FileHandle.nullDevice
        try process.run(); process.waitUntilExit(); #expect(process.terminationStatus == 0)
    }

    /// Deterministic changing chords provide a musical fingerprint with precise,
    /// known boundaries. Each episode has unrelated material around the same OP.
    private func fixture(_ root: URL, episode: Int, start: Int, length: Int, tail: Int = 20, language: String = "eng", theme: Int = 10000) throws -> URL {
        let rate = 11025, seconds = start + length + tail
        var pcm = Data(capacity: seconds * rate * 2)
        for sample in 0..<(seconds * rate) {
            let t = Double(sample) / Double(rate), inTheme = t >= Double(start) && t < Double(start + length)
            let local = inTheme ? t - Double(start) : t
            var seed = UInt64(Int(local * 4) + (inTheme ? theme : episode * 100000))
            seed = seed &* 6364136223846793005 &+ 1442695040888963407
            let note = Double((seed >> 32) % 36)
            let frequency = 110 * pow(2, note / 12)
            let envelope = min(1, (local * 4 - floor(local * 4)) * 25)
            let value = envelope * (sin(local * frequency * 2 * .pi) + 0.5 * sin(local * frequency * 3 * .pi) + 0.3 * sin(local * frequency * 4 * .pi))
            var word = Int16(value * 9000).littleEndian
            withUnsafeBytes(of: &word) { pcm.append(contentsOf: $0) }
        }
        let raw = root.appendingPathComponent("\(episode).pcm"); try pcm.write(to: raw)
        let url = root.appendingPathComponent("Anime S01E0\(episode).mkv")
        try run(try #require(IntroAnalysis.executable("ffmpeg")), ["-nostdin", "-v", "error", "-f", "s16le", "-ar", "11025", "-ac", "1", "-i", raw.path,
                                                                  "-c:a", "aac", "-b:a", "64k", "-metadata:s:a:0", "language=\(language)", "-y", url.path])
        return url
    }

    @Test(.enabled(if: IntroAnalysis.executable("fpcalc") != nil && IntroAnalysis.executable("ffmpeg") != nil))
    func skipIntervalBeginsAtTheFirstMatchingAudioWindow() async throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let coldOpen = try fixture(root, episode: 1, start: 10, length: 90)
        let immediate = try fixture(root, episode: 2, start: 0, length: 90)
        _ = try fixture(root, episode: 3, start: 0, length: 90, tail: 35)
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        func analyze(_ media: URL, duration: Double) async -> IntroAnalysis.Result {
            let analysis = IntroAnalysis(store: store)
            let request = IntroAnalysis.Request(media: media, stream: 0, audioOrdinal: 0,
                language: "eng", trackKey: "eng", duration: duration)
            let result = await withCheckedContinuation { continuation in
                analysis.analyze(request) { continuation.resume(returning: $0) }
            }
            withExtendedLifetime(analysis) {}
            return result
        }
        let fresh = await analyze(coldOpen, duration: 120)
        let skip = try #require(fresh.skipInterval)
        let interval = try #require(fresh.interval)
        #expect(abs(skip.start - 10) <= IntroDetection.step)
        #expect(interval.start > skip.start + 1 && skip.end == interval.end)
        let cached = await analyze(coldOpen, duration: 120)
        #expect(cached.skipInterval == skip && cached.interval == interval)
        let atZero = await analyze(immediate, duration: 110)
        #expect(atZero.skipInterval?.contains(0) == true)
        #expect(abs(try #require(atZero.interval).end - 90) < 1)
    }

    @Test(.enabled(if: IntroAnalysis.executable("fpcalc") != nil && IntroAnalysis.executable("ffmpeg") != nil))
    func realAudioPipelineLongOpeningCacheAndCancellation() async throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let a = try fixture(root, episode: 1, start: 12, length: 90)
        _ = try fixture(root, episode: 2, start: 25, length: 90)
        _ = try fixture(root, episode: 3, start: 35, length: 90)
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let analysis = IntroAnalysis(store: store)
        // mpv reports "en" for a Matroska track that FFprobe identifies as "eng".
        let request = IntroAnalysis.Request(media: a, stream: 0, audioOrdinal: 0, language: "en", trackKey: "eng", duration: 123)
        let result = await withCheckedContinuation { continuation in analysis.analyze(request) { continuation.resume(returning: $0) } }
        let interval = try #require(result.interval, Comment(rawValue: result.message))
        #expect(abs(interval.start - 12) <= 3)
        #expect(abs(try #require(result.skipOfferStart) - 12) < 0.5)
        #expect(abs(interval.end - 102) <= 3)
        let identity = try #require(IntroMediaIdentity(url: a))
        #expect(store.detection(for: identity, track: "eng")?.interval == interval)
        #expect(store.detection(for: identity, track: "other") == nil)
        let cached = await withCheckedContinuation { continuation in analysis.analyze(request) { continuation.resume(returning: $0) } }
        #expect(cached.interval == interval)
        let blockedCache = root.appendingPathComponent("not-a-directory")
        try Data([0]).write(to: blockedCache)
        let uncachedAnalysis = IntroAnalysis(store: IntroStore(directory: blockedCache))
        let uncached = await withCheckedContinuation { continuation in uncachedAnalysis.analyze(request) { continuation.resume(returning: $0) } }
        #expect(uncached.interval == interval)
        #expect(uncached.message.contains("could not be cached"))
        let disabledStore = IntroStore(directory: root.appendingPathComponent("disabled-cache"), maximumBytes: 0)
        let disabledAnalysis = IntroAnalysis(store: disabledStore)
        let unsaved = await withCheckedContinuation { continuation in disabledAnalysis.analyze(request) { continuation.resume(returning: $0) } }
        #expect(unsaved.interval == interval, "Disabling storage must preserve matching against nearby files")
        #expect(disabledStore.storage.usageBytes == 0)
        // Cancel before callback delivery on the same main queue used by the app.
        await MainActor.run {
            analysis.analyze(request) { _ in Issue.record("Cancelled result was delivered") }
            analysis.cancel()
        }
        try await Task.sleep(nanoseconds: 200_000_000)
        try FileManager.default.removeItem(at: root.appendingPathComponent("Anime S01E02.mkv"))
        #expect(store.detection(for: identity, track: "eng") == nil)
        let missing = await withCheckedContinuation { continuation in analysis.analyze(request) { continuation.resume(returning: $0) } }
        #expect(missing.interval == interval) // Retained reference fingerprints survive source removal.
    }

    @Test(.enabled(if: IntroAnalysis.executable("fpcalc") != nil && IntroAnalysis.executable("ffmpeg") != nil))
    func automaticSearchPassesEpisodesWithoutOpeningsAndStopsAtConsensus() async throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        for episode in [1, 2] { _ = try fixture(root, episode: episode, start: 30, length: 0) }
        try Data("unreadable media".utf8).write(to: root.appendingPathComponent("Anime S01E05.mkv"))
        let media = try fixture(root, episode: 3, start: 12, length: 90)
        _ = try fixture(root, episode: 4, start: 25, length: 90)
        _ = try fixture(root, episode: 6, start: 35, length: 90)
        let untouched = try fixture(root, episode: 7, start: 20, length: 90)
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let analysis = IntroAnalysis(store: store)
        let request = IntroAnalysis.Request(media: media, stream: 0, audioOrdinal: 0, language: "eng", trackKey: "eng", duration: 122)
        let result = await withCheckedContinuation { continuation in analysis.analyze(request) { continuation.resume(returning: $0) } }
        let interval = try #require(result.interval, Comment(rawValue: result.message))
        #expect(abs(interval.start - 12) <= 3 && abs(interval.end - 102) <= 3)
        let identity = try #require(IntroMediaIdentity(url: media))
        let saved = try #require(store.detection(for: identity, track: "eng"))
        #expect(Set(saved.references.compactMap { IntroEpisode(filename: URL(fileURLWithPath: $0.path).lastPathComponent)?.number }) == [4, 6])
        let untouchedIdentity = try #require(IntroMediaIdentity(url: untouched))
        #expect(store.fingerprint(for: untouchedIdentity, stream: 0) == nil)
    }

    @Test(.enabled(if: IntroAnalysis.executable("fpcalc") != nil && IntroAnalysis.executable("ffmpeg") != nil))
    func outroAudioUsesTailOffsetsPreservesScenesAndSeparatesCaches() async throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        for tail in [20, 0] {
            let folder = root.appendingPathComponent("tail-\(tail)")
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            let media = try fixture(folder, episode: 1, start: 100, length: 45, tail: tail)
            _ = try fixture(folder, episode: 2, start: 150, length: 45, tail: tail)
            _ = try fixture(folder, episode: 3, start: 120, length: 45, tail: tail)
            let store = IntroStore(directory: folder.appendingPathComponent("cache"))
            let analysis = IntroAnalysis(store: store)
            let request = IntroAnalysis.Request(media: media, stream: 0, audioOrdinal: 0, language: "eng", trackKey: "eng",
                                                duration: Double(145 + tail), kind: .outro)
            let result = await withCheckedContinuation { continuation in analysis.analyze(request) { continuation.resume(returning: $0) } }
            let interval = try #require(result.interval, Comment(rawValue: result.message))
            #expect(abs(interval.start - 100) <= 3 && abs(interval.end - 145) <= 3)
            if tail == 0 { #expect(interval.end == request.duration) }
            let identity = try #require(IntroMediaIdentity(url: media))
            #expect(store.detection(for: identity, track: "eng", kind: .outro)?.interval == interval)
            #expect(store.detection(for: identity, track: "eng") == nil)
            #expect(store.fingerprint(for: identity, stream: 0) == nil)
            #expect(store.fingerprint(for: identity, stream: 0, kind: .outro, start: request.kind.scanStart(duration: request.duration)) == nil)
            #expect(!store.library.templates(kind: .outro).isEmpty)
            try store.saveOverride(.init(interval: nil, source: .dismissed), for: identity, kind: .outro)
            #expect(store.override(for: identity) == nil)
            #expect(store.override(for: identity, kind: .outro)?.source == .dismissed)
            let cached = await withCheckedContinuation { continuation in analysis.analyze(request) { continuation.resume(returning: $0) } }
            #expect(cached.interval == nil) // Explicit dismissal also applies to direct analysis requests.
            try store.clearOverride(for: identity, kind: .outro)
            let restored = await withCheckedContinuation { continuation in analysis.analyze(request) { continuation.resume(returning: $0) } }
            #expect(restored.interval == interval)
        }
    }

    @Test(.enabled(if: IntroAnalysis.executable("fpcalc") != nil && IntroAnalysis.executable("ffmpeg") != nil))
    func taggedAudioCanMatchSingleUntaggedReferencesButNotOtherLanguagesOrAmbiguousTracks() async throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let media = try fixture(root, episode: 1, start: 12, length: 90)
        _ = try fixture(root, episode: 2, start: 25, length: 90, language: "und")
        let reference = try fixture(root, episode: 3, start: 35, length: 90, language: "und")
        let analysis = IntroAnalysis(store: IntroStore(directory: root.appendingPathComponent("cache")))
        let request = IntroAnalysis.Request(media: media, stream: 0, audioOrdinal: 0, language: "eng", trackKey: "eng", duration: 122)
        func analyze() async -> IntroAnalysis.Result {
            await withCheckedContinuation { continuation in analysis.analyze(request) { continuation.resume(returning: $0) } }
        }
        let initial = await analyze()
        let interval = try #require(initial.interval, Comment(rawValue: initial.message))
        #expect(abs(interval.start - 12) <= 3 && abs(interval.end - 102) <= 3)

        let ffmpeg = try #require(IntroAnalysis.executable("ffmpeg"))
        let replacement = root.appendingPathComponent("replacement.mka")
        try run(ffmpeg, ["-nostdin", "-v", "error", "-i", reference.path, "-map", "0:a:0", "-c", "copy",
                         "-metadata:s:a:0", "language=spa", "-y", replacement.path])
        try FileManager.default.removeItem(at: reference)
        try FileManager.default.moveItem(at: replacement, to: reference)
        let differentLanguage = await analyze()
        #expect(differentLanguage.interval == nil)

        try run(ffmpeg, ["-nostdin", "-v", "error", "-i", reference.path, "-map", "0:a:0", "-map", "0:a:0", "-c", "copy",
                         "-metadata:s:a:0", "language=und", "-metadata:s:a:1", "language=und", "-y", replacement.path])
        try FileManager.default.removeItem(at: reference)
        try FileManager.default.moveItem(at: replacement, to: reference)
        let ambiguous = await analyze()
        #expect(ambiguous.interval == nil)
    }

    @Test(.enabled(if: IntroAnalysis.executable("fpcalc") != nil && IntroAnalysis.executable("ffmpeg") != nil))
    func standaloneEpisodesLearnMultipleThemesWithoutOriginalFiles() async throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let cache = root.appendingPathComponent("cache")
        for kind in EpisodeSegmentKind.allCases {
            for number in 1...7 {
                let folder = root.appendingPathComponent("\(kind.rawValue)-download-\(number)")
                try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
                let start = (kind == .intro ? 12 : 100) + number * 3, length = 45
                let generated = try fixture(folder, episode: number, start: start, length: length,
                                            theme: (4...6).contains(number) ? 34567 : 10000)
                let media = folder.appendingPathComponent("download-\(number).mkv")
                try FileManager.default.moveItem(at: generated, to: media)
                let duration = Double(start + length + 20)
                // A fresh service/store represents relaunching between weekly downloads.
                let analysis = IntroAnalysis(store: IntroStore(directory: cache))
                func analyze(_ url: URL) async -> IntroAnalysis.Result {
                    await withCheckedContinuation { continuation in
                        analysis.analyze(.init(media: url, stream: 0, audioOrdinal: 0, language: "eng", trackKey: "eng",
                                               duration: duration, kind: kind)) { continuation.resume(returning: $0) }
                    }
                }
                let result = await analyze(media)
                if [3, 6, 7].contains(number) {
                    let interval = try #require(result.interval, Comment(rawValue: "\(kind) episode \(number): \(result.message)"))
                    #expect(abs(interval.start - Double(start)) <= 3 && abs(interval.end - Double(start + length)) <= 3)
                } else if [1, 4].contains(number) {
                    #expect(result.interval == nil, "A first appearance must not establish a theme")
                } else if let interval = result.interval {
                    #expect(abs(interval.start - Double(start)) <= 3 && abs(interval.end - Double(start + length)) <= 3)
                }
                if number == 1 {
                    let copies = root.appendingPathComponent("\(kind.rawValue)-copies")
                    try FileManager.default.createDirectory(at: copies, withIntermediateDirectories: true)
                    let copy = copies.appendingPathComponent(media.lastPathComponent)
                    try FileManager.default.copyItem(at: media, to: copy)
                    #expect(await analyze(copy).interval == nil)
                    let renamed = copies.appendingPathComponent("Anime S01E99.mkv")
                    try FileManager.default.moveItem(at: copy, to: renamed)
                    #expect(await analyze(renamed).interval == nil)
                    try FileManager.default.removeItem(at: renamed)
                }
                if number == 7 {
                    for filename in ["Other S01E08.mkv", "Anime S02E08.mkv"] {
                        let unrelated = folder.appendingPathComponent(filename)
                        try FileManager.default.copyItem(at: media, to: unrelated)
                        #expect(await analyze(unrelated).interval != nil, "Changing the title or season label cannot block an audio match")
                        try FileManager.default.removeItem(at: unrelated)
                    }
                }
                try FileManager.default.removeItem(at: media)
            }
        }
    }

    @Test(.enabled(if: IntroAnalysis.executable("fpcalc") != nil && IntroAnalysis.executable("ffmpeg") != nil))
    func retainedObservationsFeedStandaloneMatchingAndDismissalWithdrawsEvidence() async throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let analysis = IntroAnalysis(store: store)
        var identities: [IntroMediaIdentity] = []
        for number in 1...3 {
            // Separate folders: each episode is standalone when analyzed.
            let folder = root.appendingPathComponent("download-\(number)")
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            let start = 12 + number * 3
            let media = try fixture(folder, episode: number, start: start, length: 45)
            identities.append(try #require(IntroMediaIdentity(url: media)))
            let request = IntroAnalysis.Request(media: media, stream: 0, audioOrdinal: 0, language: "eng",
                trackKey: "eng", duration: Double(start + 65))
            func analyze() async -> IntroAnalysis.Result {
                await withCheckedContinuation { continuation in
                    analysis.analyze(request) { continuation.resume(returning: $0) }
                }
            }
            let result = await analyze()
            if number < 3 {
                #expect(result.interval == nil, "A weaker match needs two earlier episodes")
            } else {
                let interval = try #require(result.interval, "Both retained fingerprints confirm the opening")
                #expect(abs(interval.start - Double(start)) <= 3 && abs(interval.end - Double(start + 45)) <= 3)
                try store.saveOverride(.init(interval: nil, source: .dismissed), for: identities[0])
                #expect(await analyze().interval == nil, "Dismissed episodes cannot confirm future matches")
            }
            try FileManager.default.removeItem(at: media)
        }
    }

    @Test(.enabled(if: IntroAnalysis.executable("fpcalc") != nil && IntroAnalysis.executable("ffmpeg") != nil))
    func strongCachedPairWorksOfflineButWeakerPairsNeedIndependentConsensus() async throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        func noise(_ count: Int, _ seed: UInt64) -> [UInt32] {
            var state = seed
            return (0..<count).map { _ in
                state = state &* 6364136223846793005 &+ 1442695040888963407
                return UInt32(truncatingIfNeeded: state >> 16)
            }
        }
        let theme = noise(600, 99), primary = noise(300, 1) + theme + noise(400, 2)
        let media = root.appendingPathComponent("watch.mkv")
        try Data([1]).write(to: media)
        let identity = try #require(IntroMediaIdentity(url: media))
        for strong in [true, false] {
            let store = IntroStore(directory: root.appendingPathComponent(strong ? "strong" : "weaker"))
            try store.saveFingerprint(primary, for: identity, stream: 0)
            func reference(_ name: String, words: [UInt32]) throws -> IntroMediaIdentity {
                let file = root.appendingPathComponent(name)
                try Data([2]).write(to: file)
                let id = try #require(IntroMediaIdentity(url: file))
                try store.saveObservation(.init(episode: nil, kind: .intro, identity: id, stream: 0,
                    audioOrdinal: 0, audioTrackCount: 1, language: "eng", duration: 300, words: words))
                return id
            }
            let words = noise(400, 3) + theme.map { $0 ^ (strong ? 1 : 31) } + noise(300, 4)
            let ref = try reference("reference.mkv", words: words)
            let request = IntroAnalysis.Request(media: media, stream: 0, audioOrdinal: 0, language: "eng", trackKey: "eng", duration: 300)
            func analyze() async -> IntroAnalysis.Result {
                let service = IntroAnalysis(store: store)
                let result = await withCheckedContinuation { continuation in service.analyze(request) { continuation.resume(returning: $0) } }
                withExtendedLifetime(service) {}
                return result
            }
            let result = await analyze()
            if strong {
                let interval = try #require(result.interval)
                #expect(store.detection(for: identity, track: "eng")?.strongPair == true)
                #expect(store.detection(for: identity, track: "eng")?.references.count == 1)
                try FileManager.default.removeItem(atPath: ref.path)
                let offline = await analyze()
                #expect(offline.interval == interval, Comment(rawValue: "Offline: \(offline.message), templates=\(store.library.templates(kind: .intro).count), files=\((try? FileManager.default.subpathsOfDirectory(atPath: store.storage.directory.path)) ?? [])"))
            } else {
                #expect(result.interval == nil)
                _ = try reference("copy.mkv", words: words.map { $0 ^ 1 })
                #expect(await analyze().interval == nil, "A re-encoded copy cannot provide the second weak reference")
                _ = try reference("independent.mkv", words: noise(450, 5) + theme.map { $0 ^ 31 } + noise(350, 6))
                #expect(await analyze().interval != nil)
                #expect(store.detection(for: identity, track: "eng")?.references.count == 2)
                #expect(store.detection(for: identity, track: "eng")?.strongPair != true)
            }
        }
    }

    @Test(.enabled(if: ProcessInfo.processInfo.environment["PLAYER_INTRO_SAMPLE"] != nil))
    func suppliedLocalSample() async throws {
        let path = try #require(ProcessInfo.processInfo.environment["PLAYER_INTRO_SAMPLE"])
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: root) }
        if let cache = ProcessInfo.processInfo.environment["PLAYER_INTRO_SAMPLE_CACHE"] {
            try FileManager.default.copyItem(at: URL(fileURLWithPath: cache), to: root)
        }
        let analysis = IntroAnalysis(store: IntroStore(directory: root))
        let start = Date()
        let probe = Process(); let pipe = Pipe()
        probe.executableURL = URL(fileURLWithPath: try #require(IntroAnalysis.executable("ffprobe")))
        probe.arguments = ["-v", "error", "-select_streams", "a", "-show_entries", "stream=index:stream_tags=language:format=duration", "-of", "json", path]
        probe.standardOutput = pipe
        try probe.run()
        let data = pipe.fileHandleForReading.readDataToEndOfFile(); probe.waitUntilExit()
        struct Metadata: Decodable {
            struct Stream: Decodable { let index: Int; let tags: [String: String]? }
            struct Format: Decodable { let duration: String }
            let streams: [Stream]; let format: Format
        }
        let metadata = try JSONDecoder().decode(Metadata.self, from: data)
        let kind: EpisodeSegmentKind = ProcessInfo.processInfo.environment["PLAYER_SEGMENT_KIND"] == "outro" ? .outro : .intro
        let request = IntroAnalysis.Request(media: URL(fileURLWithPath: path), stream: try #require(metadata.streams.first?.index), audioOrdinal: 0,
                                            language: metadata.streams.first?.tags?["language"], trackKey: "sample",
                                            duration: try #require(Double(metadata.format.duration)), kind: kind, audioTrackCount: metadata.streams.count)
        let result = await withCheckedContinuation { continuation in analysis.analyze(request) { continuation.resume(returning: $0) } }
        if ProcessInfo.processInfo.environment["PLAYER_INTRO_EXPECT_ABSENT"] == "1" {
            #expect(result.interval == nil)
            #expect(result.message == "No confident \(kind.rawValue) match.")
            print("Local sample without opening: \(result.message), analysis \(Date().timeIntervalSince(start)) seconds")
            return
        }
        let interval = try #require(result.interval, Comment(rawValue: result.message))
        print("Local \(kind.rawValue): \(interval.start)–\(interval.end), analysis \(Date().timeIntervalSince(start)) seconds")
        if let expected = ProcessInfo.processInfo.environment["PLAYER_INTRO_EXPECT_OFFER_START"].flatMap(Double.init) {
            let offer = try #require(result.skipOfferStart)
            print("Manual skip available at \(offer) seconds")
            #expect(abs(offer - expected) <= IntroDetection.step)
        }
        #expect((20...(kind == .intro ? 180.0 : 303.0)).contains(interval.end - interval.start))
        if let expected = ProcessInfo.processInfo.environment["PLAYER_INTRO_EXPECT_START"].flatMap(Double.init) {
            #expect(abs(interval.start - expected) < 1)
        }
        if let expected = ProcessInfo.processInfo.environment["PLAYER_INTRO_EXPECT_END"].flatMap(Double.init) {
            #expect(abs(interval.end - expected) < 1)
        }
    }
}
