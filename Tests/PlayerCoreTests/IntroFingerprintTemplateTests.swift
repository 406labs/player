import Foundation
import Testing
@testable import PlayerCore

struct IntroFingerprintTemplateTests {
    private func noise(_ count: Int, _ seed: UInt64) -> [UInt32] {
        var state = seed
        return (0..<count).map { _ in
            state = state &* 6364136223846793005 &+ 1442695040888963407
            return UInt32(truncatingIfNeeded: state >> 16)
        }
    }
    private func snapshot(_ root: URL, _ number: Int, kind: EpisodeSegmentKind = .intro,
                          theme: UInt64 = 99, bits: UInt32 = 0, terminal: Bool = false) throws -> IntroFingerprintSnapshot {
        let file = root.appendingPathComponent("download-\(number).mkv")
        try Data([UInt8(number)]).write(to: file)
        let words = noise(200 + number * 40, UInt64(number)) + noise(600, theme).map { $0 ^ bits } +
            (terminal ? [] : noise(300, UInt64(number + 100)))
        let duration = kind == .intro ? 300 : 2 * (Double(words.count) * IntroDetection.step + IntroDetection.delay)
        return .init(episode: nil, kind: kind, identity: try #require(IntroMediaIdentity(url: file)), stream: 0,
                     audioOrdinal: 0, audioTrackCount: 1, language: "eng", duration: duration, words: words)
    }
    private func confirm(_ primary: IntroFingerprintSnapshot, _ references: [IntroFingerprintSnapshot]) throws -> IntroFingerprintConfirmation {
        var consensus = IntroFingerprintConsensus(primary)
        for reference in references { if let match = consensus.consider(reference) { return match } }
        throw NSError(domain: "No confirmation", code: 1)
    }
    private func root() throws -> URL {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        return root
    }

    @Test func compactReferencesAreSharedAcrossShiftedEpisodesAndRelaunches() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        for kind in EpisodeSegmentKind.allCases {
            let store = IntroStore(directory: root.appendingPathComponent(kind.rawValue))
            let a = try snapshot(root, 1, kind: kind), b = try snapshot(root, 2, kind: kind, bits: 1)
            try store.saveObservation(a); try store.saveObservation(b)
            let confirmed = try confirm(a, [b])
            #expect(try store.compact(a, confirmation: confirmed))
            let template = try #require(store.library.templates(kind: kind).first)
            #expect(template.words.count < a.words.count)
            #expect(template.members.count == 2 && template.requiredEvidence == 2)
            try store.saveObservation(a)
            #expect(Array(store.library.references(for: nil, kind: kind)).isEmpty)
            #expect(store.fingerprint(for: a.identity, stream: 0, kind: kind) == nil)
            try FileManager.default.removeItem(atPath: a.identity.path)
            try FileManager.default.removeItem(atPath: b.identity.path)
            let relaunched = IntroStore(directory: store.storage.directory)
            #expect(relaunched.knownCompactMatch(identity: a.identity, stream: 0, kind: kind,
                language: "en", ordinal: 0, liveFiles: [:])?.interval == confirmed.interval)
            for number in 3...8 {
                let next = try snapshot(root, number, kind: kind, bits: 3)
                let (shared, interval) = try #require(relaunched.compactMatch(next, liveFiles: [:]))
                #expect(shared.id == template.id)
                let expected = kind.scanStart(duration: next.duration) + Double(200 + number * 40) * IntroDetection.step + IntroDetection.delay / 2
                #expect(abs(interval.start - expected) < 0.01)
                try relaunched.saveObservation(next)
                try relaunched.attach(next, interval: interval, to: shared)
                #expect(Array(relaunched.library.references(for: nil, kind: kind)).isEmpty)
            }
            let final = try #require(relaunched.library.templates(kind: kind).first)
            #expect(relaunched.library.templates(kind: kind).count == 1)
            #expect(final.words == template.words && final.members.count == 8)
            #expect(final.requiredEvidence == 2)
        }
    }

    @Test func titleSequenceStopsBeforeAudioSharedByOnlyTwoEpisodes() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        for extra in [34, 80] {
            let theme = noise(800, 99)
            func recording(_ number: Int, _ bits: UInt32) throws -> IntroFingerprintSnapshot {
                let base = try snapshot(root, number)
                let shared = theme.prefix(720 + (number == 2 ? 0 : extra)).map { $0 ^ bits }
                let words = noise(310 + number * 40, UInt64(number)) + shared + noise(300, UInt64(number + 100))
                return .init(episode: nil, kind: .intro, identity: base.identity, stream: 0,
                             audioOrdinal: 0, audioTrackCount: 1, language: "jpn", duration: 300, words: words)
            }
            let primary = try recording(1, 0), b = try recording(2, 7), c = try recording(3, 11)
            for refs in [[b, c], [c, b]] {
                var consensus = IntroFingerprintConsensus(primary)
                let first = consensus.consider(refs[0])
                #expect(first == nil)
                let result = consensus.consider(refs[1])
                if extra == 80 {
                    #expect(result == nil)
                } else {
                    let confirmation = try #require(result)
                    #expect(!confirmation.strongPair && confirmation.referenceIntervals.count == 2)
                    let timing = IntroSkipTiming(interval: confirmation.interval,
                                                 fingerprintStart: confirmation.interval.start, kind: .intro)
                    #expect(abs(timing.offerStart - 350 * IntroDetection.step) < 0.01)
                    for span in [confirmation.interval] + Array(confirmation.referenceIntervals.values) {
                        #expect(abs(span.length - 720 * IntroDetection.step) < 0.01)
                    }
                }
            }
        }
    }

    @Test func weakConsensusRetainsThreeFoundersAndDismissalWithdrawsProof() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let a = try snapshot(root, 1), b = try snapshot(root, 2, bits: 31), c = try snapshot(root, 3, bits: 31)
        var consensus = IntroFingerprintConsensus(a)
        let pair = consensus.consider(b)
        #expect(pair == nil)
        let triple = consensus.consider(c)
        let confirmed = try #require(triple)
        #expect(!confirmed.strongPair)
        #expect(try store.compact(a, confirmation: confirmed))
        let template = try #require(store.library.templates(kind: .intro).first)
        #expect(template.requiredEvidence == 3)
        let next = try snapshot(root, 4)
        #expect(store.compactMatch(next, liveFiles: [:]) != nil)
        try store.saveOverride(.init(interval: nil, source: .dismissed), for: b.identity)
        #expect(store.compactMatch(next, liveFiles: [:]) == nil)
        try store.clearOverride(for: b.identity)
        #expect(store.compactMatch(next, liveFiles: [:]) != nil)
        try Data([0, 0]).write(to: URL(fileURLWithPath: b.identity.path))
        let replacement = try #require(IntroMediaIdentity(url: URL(fileURLWithPath: b.identity.path)))
        #expect(store.compactMatch(next, liveFiles: [b.identity.path: replacement]) == nil)
        #expect(store.compactMatch(next, liveFiles: [:]) == nil)
    }

    @Test func changedThemesStayUnmatchedUntilIndependentlyConfirmed() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let a = try snapshot(root, 1), b = try snapshot(root, 2)
        #expect(try store.compact(a, confirmation: confirm(a, [b])))
        let new = try snapshot(root, 3, theme: 1234)
        #expect(store.compactMatch(new, liveFiles: [:]) == nil)
        try store.saveObservation(new)
        #expect(store.fingerprint(for: new.identity, stream: 0) == new.words)
        let next = try snapshot(root, 4, theme: 1234)
        #expect(try store.compact(next, confirmation: confirm(next, [new])))
        #expect(store.library.templates(kind: .intro).count == 2)
        #expect(store.fingerprint(for: new.identity, stream: 0) == nil)
        #expect(store.compactMatch(try snapshot(root, 5, theme: 1234), liveFiles: [:]) != nil)
        #expect(store.compactMatch(try snapshot(root, 6), liveFiles: [:]) != nil)
    }

    @Test func compactReferencesRejectPartialAndAmbiguousMatches() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let a = try snapshot(root, 1), b = try snapshot(root, 2), next = try snapshot(root, 3)
        #expect(try store.compact(a, confirmation: confirm(a, [b])))
        func modified(_ words: [UInt32]) -> IntroFingerprintSnapshot {
            .init(episode: nil, kind: .intro, identity: next.identity, stream: 0, audioOrdinal: 0,
                  audioTrackCount: 1, language: "eng", duration: 600, words: words)
        }
        let theme = noise(600, 99)
        #expect(store.compactMatch(modified(noise(200, 5) + Array(theme.prefix(400)) + noise(300, 6)), liveFiles: [:]) == nil)
        #expect(store.compactMatch(modified(noise(200, 5) + theme + noise(200, 6) + theme + noise(200, 7)), liveFiles: [:]) == nil)
    }

    @Test func compactOutroPreservesPhysicalEndChecks() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let a = try snapshot(root, 1, kind: .outro, terminal: true)
        let b = try snapshot(root, 2, kind: .outro, terminal: true)
        #expect(try store.compact(a, confirmation: confirm(a, [b])))
        let next = try snapshot(root, 3, kind: .outro, terminal: true)
        let (_, interval) = try #require(store.compactMatch(next, liveFiles: [:]))
        #expect(interval.end == next.duration)
        // The same credits can end a couple of seconds earlier on another release.
        func shortened(_ count: Int) -> IntroFingerprintSnapshot {
            .init(episode: nil, kind: .outro, identity: next.identity, stream: 0,
                  audioOrdinal: 0, audioTrackCount: 1, language: "eng",
                  duration: next.duration - 2 * Double(count) * IntroDetection.step,
                  words: Array(next.words.dropLast(count)))
        }
        let early = shortened(20)
        let pair = try confirm(early, [a])
        #expect(pair.interval.end == early.duration)
        #expect(store.compactMatch(early, liveFiles: [:])?.1 == pair.interval)
        #expect(store.compactMatch(shortened(25), liveFiles: [:]) == nil)
        let truncated = IntroFingerprintSnapshot(episode: nil, kind: .outro, identity: next.identity, stream: 0,
            audioOrdinal: 0, audioTrackCount: 1, language: "eng", duration: next.duration + 40, words: next.words)
        #expect(store.compactMatch(truncated, liveFiles: [:]) == nil)
    }

    @Test func migrationCompactsAndDeduplicatesButRetainsUnknownsAndResumes() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        for number in 1...8 { try store.saveObservation(snapshot(root, number)) }
        let unknown = try snapshot(root, 9, theme: 1234)
        try store.saveObservation(unknown)
        let before = store.storage.usageBytes
        #expect(!store.compactStoredFingerprints(shouldContinue: { false }))
        #expect(store.storage.usageBytes == before)
        #expect(store.compactStoredFingerprints())
        #expect(store.library.templates(kind: .intro).count == 1)
        #expect(store.library.templates(kind: .intro).first?.members.count == 8)
        #expect(store.fingerprint(for: unknown.identity, stream: 0) == unknown.words)
        #expect(Array(store.library.references(for: nil, kind: .intro)).count == 1)
        #expect(store.storage.usageBytes < before / 2)
        let after = store.storage.usageBytes
        #expect(store.compactStoredFingerprints())
        #expect(store.storage.usageBytes == after)
    }

    @Test func sharedFingerprintParticipatesInLRUAndZeroBudget() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let a = try snapshot(root, 1), b = try snapshot(root, 2)
        #expect(try store.compact(a, confirmation: confirm(a, [b]), lastUsed: Date(timeIntervalSince1970: 100)))
        let template = try #require(store.library.templates(kind: .intro).first)
        let templateSize = store.storage.usageBytes
        let unknown = try snapshot(root, 3, theme: 1234)
        try store.saveObservation(unknown)
        #expect(store.knownCompactMatch(identity: a.identity, stream: 0, kind: .intro, language: "eng", ordinal: 0, liveFiles: [:]) != nil)
        let relaunch = IntroStore(directory: store.storage.directory, maximumBytes: templateSize)
        relaunch.storage.enforceLimit()
        #expect(relaunch.library.templates(kind: .intro).first?.id == template.id)
        #expect(relaunch.fingerprint(for: unknown.identity, stream: 0) == nil)
        relaunch.storage.clear()
        #expect(relaunch.library.templates(kind: .intro).isEmpty && relaunch.storage.usageBytes == 0)
        let disabled = IntroStore(directory: root.appendingPathComponent("disabled"), maximumBytes: 0)
        #expect(try !disabled.compact(a, confirmation: confirm(a, [b])))
        #expect(disabled.storage.usageBytes == 0)
    }

    @Test func reconfirmationReusesSharedFingerprintAndStrongEvidenceIsNotReplacedByWeakVotes() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let a = try snapshot(root, 1), weak = try snapshot(root, 2, bits: 7), strong = try snapshot(root, 3, bits: 1)
        let confirmed = try confirm(a, [weak, strong])
        #expect(confirmed.strongPair)
        #expect(try store.compact(a, confirmation: confirmed))
        let original = try #require(store.library.templates(kind: .intro).first)
        #expect(original.members[1].identity == strong.identity)
        try store.saveOverride(.init(interval: nil, source: .dismissed), for: weak.identity)
        let next = try snapshot(root, 4)
        #expect(store.compactMatch(next, liveFiles: [:]) != nil)
        #expect(try store.compact(next, confirmation: confirm(next, [strong])))
        #expect(store.library.templates(kind: .intro).count == 1)
        #expect(store.library.templates(kind: .intro).first?.id == original.id)
    }

    @Test func failedMigrationPreservesWindowsAndCanRetry() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let a = try snapshot(root, 1), b = try snapshot(root, 2)
        try store.saveObservation(a); try store.saveObservation(b)
        let blocker = store.storage.directory.appendingPathComponent("Library-v1/Templates-v1")
        try Data([0]).write(to: blocker)
        #expect(!store.compactStoredFingerprints())
        #expect(store.fingerprint(for: a.identity, stream: 0) == a.words)
        #expect(store.fingerprint(for: b.identity, stream: 0) == b.words)
        try FileManager.default.removeItem(at: blocker)
        #expect(store.compactStoredFingerprints())
        #expect(store.library.templates(kind: .intro).count == 1)
    }

    @Test func learningAThemeAlsoCompactsOlderMatchingWindowsWithoutReopeningThem() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let old = try (1...6).map { try snapshot(root, $0) }
        for item in old { try store.saveObservation(item) }
        let unknown = try snapshot(root, 7, theme: 1234)
        try store.saveObservation(unknown)
        #expect(try store.compact(old[0], confirmation: confirm(old[0], [old[1]])))
        #expect(store.library.templates(kind: .intro).count == 1)
        #expect(store.library.templates(kind: .intro).first?.members.count == 6)
        #expect(Array(store.library.references(for: nil, kind: .intro)).map(\.identity) == [unknown.identity])
    }

    @Test func noisierFullSequenceCanReuseConfirmedThemeButCannotEstablishANewOne() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        for kind in EpisodeSegmentKind.allCases {
            let store = IntroStore(directory: root.appendingPathComponent(kind.rawValue))
            let a = try snapshot(root, 1, kind: kind), b = try snapshot(root, 2, kind: kind)
            let noisy = try snapshot(root, 3, kind: kind, bits: 127)
            var discovery = IntroFingerprintConsensus(noisy)
            let first = discovery.consider(a), second = discovery.consider(b)
            #expect(first == nil && second == nil, "The fallback must not weaken new-theme discovery")
            #expect(try store.compact(a, confirmation: confirm(a, [b])))
            let (_, interval) = try #require(store.compactMatch(noisy, liveFiles: [:]))
            let expected = kind.scanStart(duration: noisy.duration) + 320 * IntroDetection.step + IntroDetection.delay / 2
            #expect(abs(interval.start - expected) < 0.01)
            #expect(abs(interval.end - interval.start - 600 * IntroDetection.step) < 0.01)
        }
    }

    @Test func shortOpeningRecoversBothEdgesFromReferencesAndSupersedesCachedInset() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let theme = noise(240, 99)
        func episode(_ number: Int, noisyEdges: Bool = false) throws -> IntroFingerprintSnapshot {
            let base = try snapshot(root, number)
            let audio = theme.enumerated().map { index, word in
                noisyEdges && !(36..<204).contains(index) ? word ^ 511 : word
            }
            return .init(episode: nil, kind: .intro, identity: base.identity, stream: 0,
                         audioOrdinal: 0, audioTrackCount: 1, language: "eng", duration: 300,
                         words: noise(number * 100, UInt64(number)) + audio + noise(200, UInt64(number + 10)))
        }
        func interval(_ number: Int, inset: Int = 0) -> IntroInterval {
            let start = Double(number * 100) * IntroDetection.step + IntroDetection.delay / 2
            return .init(start: start + Double(inset) * IntroDetection.step,
                         end: start + Double(240 - inset) * IntroDetection.step)
        }
        let target = try episode(3, noisyEdges: true), a = try episode(1), b = try episode(2)
        let fresh = try confirm(target, [a, b])
        #expect(abs(fresh.interval.start - interval(3).start) < 0.01)
        #expect(abs(fresh.interval.end - interval(3).end) < 0.01)

        // Recreate the two overlapping templates retained by earlier releases.
        #expect(try store.compact(a, confirmation: confirm(a, [b])))
        let inset = IntroFingerprintTemplate(id: UUID(), kind: .intro, words: Array(target.words[200..<640]),
            offset: 200 * IntroDetection.step, requiredEvidence: 3,
            members: [.init(target, interval: interval(3, inset: 36)), .init(a, interval: interval(1, inset: 36)),
                      .init(b, interval: interval(2, inset: 36))])
        #expect(try store.library.saveTemplate(inset))
        func cached() -> IntroInterval? {
            store.knownCompactMatch(identity: target.identity, stream: 0, kind: .intro,
                                    language: "eng", ordinal: 0, liveFiles: [:])?.interval
        }
        #expect(cached() == nil)
        let (full, recovered) = try #require(store.compactMatch(target, liveFiles: [:]))
        #expect(abs(recovered.start - interval(3).start) < 0.01)
        #expect(abs(recovered.end - interval(3).end) < 0.01)
        try store.attach(target, interval: recovered, to: full)
        #expect(cached() == recovered)
    }

    @Test func noisyKnownThemeRequiresBothEdgesEveryBlockAndOneOccurrence() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let a = try snapshot(root, 1), b = try snapshot(root, 2), next = try snapshot(root, 3)
        #expect(try store.compact(a, confirmation: confirm(a, [b])))
        let theme = noise(600, 99).map { $0 ^ 127 }
        func match(_ words: [UInt32]) -> IntroInterval? {
            let snapshot = IntroFingerprintSnapshot(episode: nil, kind: .intro, identity: next.identity, stream: 0,
                audioOrdinal: 0, audioTrackCount: 1, language: "eng", duration: 600, words: words)
            return store.compactMatch(snapshot, liveFiles: [:])?.1
        }
        #expect(match(noise(200, 8) + theme + noise(200, 9)) != nil)
        #expect(match(noise(200, 8) + theme + noise(200, 9) + theme + noise(200, 10)) == nil)
        for range in [0..<24, 288..<312, 576..<600] {
            var changed = theme
            changed.replaceSubrange(range, with: noise(range.count, 88))
            #expect(match(noise(200, 8) + changed + noise(200, 9)) == nil)
        }
        #expect(match(noise(200, 8) + Array(theme.prefix(400)) + noise(200, 9)) == nil)
    }

    @Test func visualBoundariesRequireDistinctAlignedFootageAndAVisibleTransition() {
        let frames = noise(48, 77).map { UInt8(truncatingIfNeeded: $0) }
        func video(_ values: [UInt8]) -> Data {
            Data(values.flatMap { Array(repeating: $0, count: 24 * 16) })
        }
        let target = Array(repeating: UInt8(0), count: 16) + Array(frames[16...])
        // The reference cuts to the same moving sequence two frames later.
        let reference = Array(repeating: UInt8(220), count: 18) + Array(frames[16..<46])
        #expect(IntroVideoBoundary.correction(target: video(target), reference: video(reference), atStart: true) == -1)
        #expect(IntroVideoBoundary.correction(target: video(target.reversed()), reference: video(reference.reversed()),
                                             atStart: false) == 1)
        #expect(IntroVideoBoundary.correction(target: video(frames), reference: video(frames), atStart: true) == nil)
        let staticCard = video(Array(repeating: 100, count: 48))
        #expect(IntroVideoBoundary.correction(target: staticCard, reference: staticCard, atStart: true) == nil)
    }

    @Test func noisyKnownOutroStillRequiresAnActualFileEnd() throws {
        let root = try root(); defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let a = try snapshot(root, 1, kind: .outro, terminal: true)
        let b = try snapshot(root, 2, kind: .outro, terminal: true)
        #expect(try store.compact(a, confirmation: confirm(a, [b])))
        let next = try snapshot(root, 3, kind: .outro, bits: 127, terminal: true)
        #expect(store.compactMatch(next, liveFiles: [:])?.1.end == next.duration)
        let truncated = IntroFingerprintSnapshot(episode: nil, kind: .outro, identity: next.identity, stream: 0,
            audioOrdinal: 0, audioTrackCount: 1, language: "eng", duration: next.duration + 40, words: next.words)
        #expect(store.compactMatch(truncated, liveFiles: [:]) == nil)
    }
}
