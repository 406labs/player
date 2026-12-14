import Foundation

/// The original independent recordings remain the evidence. Later matches are
/// associations, never additional votes (a renamed/re-encoded copy is not a vote).
struct IntroFingerprintMember: Codable {
    let identity: IntroMediaIdentity
    let stream: Int
    let audioOrdinal: Int
    let audioTrackCount: Int
    let language: String?
    let duration: Double
    let interval: IntroInterval
    let playbackInterval: IntroInterval?
    var checkedLongerTemplates: Set<UUID>?
    let fingerprintID: String

    init(_ snapshot: IntroFingerprintSnapshot, interval: IntroInterval, playbackInterval: IntroInterval? = nil) {
        identity = snapshot.identity; stream = snapshot.stream
        audioOrdinal = snapshot.audioOrdinal; audioTrackCount = snapshot.audioTrackCount
        language = snapshot.language; duration = snapshot.duration
        self.interval = interval; self.playbackInterval = playbackInterval; fingerprintID = snapshot.fingerprintID
    }
    func accepts(language: String?, ordinal: Int) -> Bool {
        let requested = IntroFingerprintSnapshot.matchingLanguage(language)
        let stored = IntroFingerprintSnapshot.matchingLanguage(self.language)
        if requested.isEmpty { return ordinal == audioOrdinal }
        if stored.isEmpty { return audioTrackCount == 1 }
        return requested == stored && (audioTrackCount == 1 || ordinal == audioOrdinal)
    }
}

struct IntroFingerprintTemplate: Codable {
    let id: UUID
    let kind: EpisodeSegmentKind
    let words: [UInt32]
    /// Video time corresponding to the start of the cropped fingerprint array.
    let offset: Double
    let requiredEvidence: Int
    /// Founding evidence is always the first requiredEvidence entries.
    var members: [IntroFingerprintMember]

    var representative: IntroFingerprintMember { members[0] }
    func extendsOpening(in shorter: Self) -> Bool {
        kind == .intro && id != shorter.id && members.contains { full in
            shorter.members.contains { inset in
                full.identity == inset.identity && full.stream == inset.stream && full.interval.enclosesInset(inset.interval)
            }
        }
    }
    var isValid: Bool {
        guard [2, 3].contains(requiredEvidence), members.count >= requiredEvidence,
              words.count > 180, words.count <= Int((kind == .intro ? 215.0 : 335.0) / IntroDetection.step),
              offset.isFinite, offset >= 0 else { return false }
        let evidence = members.prefix(requiredEvidence)
        return Set(evidence.map { $0.identity.path }).count == requiredEvidence &&
            Set(evidence.map(\.fingerprintID)).count == requiredEvidence &&
            members.allSatisfy { $0.interval.isValid(duration: $0.duration) && $0.stream >= 0 &&
                $0.audioOrdinal >= 0 && $0.audioTrackCount > $0.audioOrdinal } &&
            representative.interval.start >= offset &&
            representative.interval.end <= offset + Double(words.count) * IntroDetection.step + IntroDetection.delay + 3
    }

    /// Use the normal match quality and ambiguity checks, but require the whole
    /// previously confirmed segment, in both directions. Never use the crop's
    /// edges as semantic boundaries or mistake a crop for the physical file end.
    func match(_ snapshot: IntroFingerprintSnapshot) -> IntroInterval? {
        guard kind == snapshot.kind,
              representative.accepts(language: snapshot.language, ordinal: snapshot.audioOrdinal) else { return nil }
        let start = kind.scanStart(duration: snapshot.duration)
        if let copy = members.first(where: { $0.fingerprintID == snapshot.fingerprintID }) {
            let shift = start - kind.scanStart(duration: copy.duration)
            let interval = IntroInterval(start: copy.interval.start + shift, end: copy.interval.end + shift)
            return interval.isValid(duration: snapshot.duration) ? interval : nil
        }
        let ends = kind == .outro ? (snapshot.duration - start, representative.duration - offset) : nil
        let forward = IntroDetection.matches(snapshot.words, words, kind: kind, endTimes: ends)
        let reverse = IntroDetection.matches(words, snapshot.words, kind: kind, endTimes: ends.map { ($0.1, $0.0) })
        let known = representative.interval
        let matched: IntroInterval
        if forward.count == 1, reverse.count == 1,
           abs(reverse[0].start + offset - known.start) <= 3,
           abs(reverse[0].end + offset - known.end) <= 3,
           abs((forward[0].end - forward[0].start) - (known.end - known.start)) <= 3 {
            matched = forward[0]
        } else {
            let relative = IntroInterval(start: known.start - offset, end: known.end - offset)
            guard let recovered = IntroDetection.matchConfirmed(snapshot.words, words, interval: relative, kind: kind),
                  forward.allSatisfy({ $0.start >= recovered.start - 3 && $0.end <= recovered.end + 3 }) else { return nil }
            matched = recovered
        }
        var interval = IntroInterval(start: matched.start + start, end: matched.end + start)
        if kind == .outro, abs(known.end - representative.duration) < 0.05 {
            // A template ending at EOF may only extend to a new file's EOF
            // when that file's audio fingerprint also proves its physical end.
            guard abs(interval.end - snapshot.duration) <= 3,
                  abs(snapshot.duration - start - (Double(snapshot.words.count) * IntroDetection.step + IntroDetection.delay)) <= 3 else { return nil }
            interval.end = snapshot.duration
        }
        guard interval.isValid(duration: snapshot.duration), kind == .outro || interval.start < snapshot.duration / 2 else { return nil }
        return interval
    }
}

/// Shared by live discovery and cache-only migration so compaction cannot lower
/// the evidence required to establish a new theme.
struct IntroFingerprintConfirmation {
    let interval: IntroInterval
    let supporting: [IntroFingerprintSnapshot]
    let strongPair: Bool
    var referenceIntervals: [String: IntroInterval] = [:]
}

struct IntroFingerprintConsensus {
    let primary: IntroFingerprintSnapshot
    private var matches: [[IntroInterval]] = []
    private var evidence: [IntroFingerprintSnapshot] = []
    private var fingerprints: Set<String> = []
    var usedSources: Set<String> = []

    init(_ primary: IntroFingerprintSnapshot) {
        self.primary = primary
        usedSources = [primary.identity.path]; fingerprints = [primary.fingerprintID]
    }
    mutating func consider(_ snapshot: IntroFingerprintSnapshot) -> IntroFingerprintConfirmation? {
        guard snapshot.kind == primary.kind, snapshot.accepts(language: primary.language, ordinal: primary.audioOrdinal),
              !usedSources.contains(snapshot.identity.path), fingerprints.insert(snapshot.fingerprintID).inserted,
              !([primary] + evidence).contains(where: { IntroDetection.sameRecording($0.words, snapshot.words) }) else { return nil }
        let kind = primary.kind, start = kind.scanStart(duration: primary.duration)
        let ends = kind == .outro ? (primary.duration - start, snapshot.duration - kind.scanStart(duration: snapshot.duration)) : nil
        let found = IntroDetection.matches(primary.words, snapshot.words, kind: kind, endTimes: ends)
            .map { IntroInterval(start: $0.start + start, end: min(primary.duration, $0.end + start)) }
        guard !found.isEmpty else { return nil }
        usedSources.insert(snapshot.identity.path); matches.append(found); evidence.append(snapshot)
        var strong: IntroInterval?
        if let pair = IntroDetection.strongPair(primary.words, snapshot.words, kind: kind, endTimes: ends),
           kind == .outro || pair.reference.start < snapshot.duration / 2 {
            let interval = IntroInterval(start: pair.primary.start + start, end: min(primary.duration, pair.primary.end + start))
            if matches.flatMap({ $0 }).allSatisfy({ abs($0.start - interval.start) <= 3 && abs($0.end - interval.end) <= 3 }) { strong = interval }
        }
        guard let interval = strong ?? IntroDetection.consensus(matches) else { return confirmSharedOpening() }
        guard interval.isValid(duration: primary.duration),
              kind == .outro || interval.start < primary.duration / 2 else { return nil }
        var supporting = zip(matches, evidence).compactMap { ranges, snapshot in
            ranges.contains { abs($0.start - interval.start) <= 3 && abs($0.end - interval.end) <= 3 } ? snapshot : nil
        }
        if strong != nil, let index = supporting.firstIndex(where: { $0.identity == snapshot.identity }) {
            supporting.insert(supporting.remove(at: index), at: 0)
        }
        // Two references can agree on just the middle when the primary's
        // encoding drifts. Check the opening they share with each other, then
        // require the primary to match that entire opening against both.
        if kind == .intro, strong == nil, interval.length < IntroDetection.shortOpening.lowerBound, supporting.count >= 2 {
            let a = supporting[0], b = supporting[1]
            let inA = IntroDetection.matches(a.words, b.words), inB = IntroDetection.matches(b.words, a.words)
            if inA.count == 1, inB.count == 1, inA[0].start < a.duration / 2, inB[0].start < b.duration / 2,
               let fromA = IntroDetection.matchConfirmed(primary.words, a.words, interval: inA[0]),
               let fromB = IntroDetection.matchConfirmed(primary.words, b.words, interval: inB[0]),
               fromA.agrees(with: fromB) {
                let full = IntroInterval(start: max(fromA.start, fromB.start), end: min(fromA.end, fromB.end))
                if full.isValid(duration: primary.duration), full.enclosesInset(interval),
                   matches.joined().allSatisfy({ $0.start >= full.start - 3 && $0.end <= full.end + 3 }) {
                    return .init(interval: full, supporting: [a, b], strongPair: false,
                                 referenceIntervals: [a.identity.path: inA[0], b.identity.path: inB[0]])
                }
            }
        }
        return .init(interval: interval, supporting: supporting, strongPair: strong != nil)
    }

    // Two episodes can share a few extra seconds after the title sequence.
    // Require a third, independent alignment to establish the earlier cut.
    private func confirmSharedOpening() -> IntroFingerprintConfirmation? {
        guard primary.kind == .intro, evidence.count == 2,
              matches[0].count == 1, matches[1].count == 1 else { return nil }
        let x = matches[0][0], y = matches[1][0]
        let common = IntroInterval(start: max(x.start, y.start), end: min(x.end, y.end))
        guard common.isValid(duration: primary.duration), common.start < primary.duration / 2,
              common.length >= 40, abs(x.start - y.start) <= 1, abs(x.end - y.end) <= 6 else { return nil }
        var intervals: [String: IntroInterval] = [:]
        for (index, ref) in evidence.enumerated() {
            let peer = IntroDetection.matches(ref.words, evidence[1 - index].words)
            let reverse = IntroDetection.matches(ref.words, primary.words)
            guard peer.count == 1, reverse.count == 1,
                  let projected = IntroDetection.matchConfirmed(ref.words, primary.words, interval: common),
                  projected.isValid(duration: ref.duration), projected.start < ref.duration / 2,
                  projected.agrees(with: peer[0]), abs(projected.start - reverse[0].start) <= 1 else { return nil }
            intervals[ref.identity.path] = projected
        }
        return .init(interval: common, supporting: evidence, strongPair: false, referenceIntervals: intervals)
    }
}

extension IntroFingerprintLibrary {
    private func templateURL(_ id: UUID, kind: EpisodeSegmentKind) -> URL {
        directory.appendingPathComponent("Templates-v1/\(kind.rawValue)/\(id.uuidString).plist")
    }
    func templates(kind: EpisodeSegmentKind) -> [IntroFingerprintTemplate] {
        let folder = directory.appendingPathComponent("Templates-v1/\(kind.rawValue)")
        let files = (try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: [.fileSizeKey])) ?? []
        return files.sorted { $0.path < $1.path }.compactMap { file in
            guard let size = try? file.resourceValues(forKeys: [.fileSizeKey]).fileSize, size < 4_194_304,
                  let data = try? Data(contentsOf: file),
                  let value = try? PropertyListDecoder().decode(IntroFingerprintTemplate.self, from: data),
                  value.isValid, value.kind == kind, file.lastPathComponent == "\(value.id.uuidString).plist" else { return nil }
            return value
        }
    }
    @discardableResult
    func saveTemplate(_ template: IntroFingerprintTemplate, lastUsed: Date? = nil) throws -> Bool {
        guard template.isValid else { return false }
        let encoder = PropertyListEncoder(); encoder.outputFormat = .binary
        let file = templateURL(template.id, kind: template.kind)
        let data = try encoder.encode(template)
        guard data.count < 4_194_304 else { return false }
        try storage.write(data, to: file, lastUsed: lastUsed)
        // A zero/tiny budget may evict the new entry immediately.
        guard let saved = try? Data(contentsOf: file),
              let decoded = try? PropertyListDecoder().decode(IntroFingerprintTemplate.self, from: saved) else { return false }
        return decoded.id == template.id && decoded.isValid
    }
    func markUsed(_ template: IntroFingerprintTemplate) { storage.touch(templateURL(template.id, kind: template.kind)) }
    func templateRecency(_ template: IntroFingerprintTemplate) -> Date {
        ((try? FileManager.default.attributesOfItem(atPath: templateURL(template.id, kind: template.kind).path)[.modificationDate]) as? Date) ?? .distantPast
    }
}

extension IntroStore {
    private typealias TemplateMatch = (IntroFingerprintTemplate, IntroInterval)

    private func preferredMatch(_ matches: [TemplateMatch], kind: EpisodeSegmentKind) -> TemplateMatch? {
        guard let first = matches.first else { return nil }
        if matches.allSatisfy({ first.1.agrees(with: $0.1) }) { return first }
        guard let longest = matches.max(by: { $0.1.length < $1.1.length }),
              kind == .intro, matches.allSatisfy({ longest.1.agrees(with: $0.1) ||
                  (longest.1.enclosesInset($0.1) && longest.0.extendsOpening(in: $0.0)) })
        else { return nil }
        return longest
    }

    private func usable(_ template: IntroFingerprintTemplate, liveFiles: [String: IntroMediaIdentity]) -> Bool {
        template.members.prefix(template.requiredEvidence).allSatisfy { member in
            let current = liveFiles[member.identity.path] ?? IntroMediaIdentity(url: URL(fileURLWithPath: member.identity.path))
            return override(for: member.identity, kind: template.kind)?.source != .dismissed &&
                (current == nil || current == member.identity)
        }
    }
    func knownCompactMatch(identity: IntroMediaIdentity, stream: Int, kind: EpisodeSegmentKind,
                           language: String?, ordinal: Int, liveFiles: [String: IntroMediaIdentity]) -> IntroSkipTiming? {
        guard override(for: identity, kind: kind)?.source != .dismissed else { return nil }
        let templates = usableTemplates(kind: kind, liveFiles: liveFiles)
        let matches = templates.compactMap { template -> TemplateMatch? in
            guard let member = template.members.first(where: { $0.identity == identity && $0.stream == stream &&
                $0.accepts(language: language, ordinal: ordinal) }) else { return nil }
            return (template, member.interval)
        }
        guard let best = preferredMatch(matches, kind: kind),
              let member = best.0.members.first(where: { $0.identity == identity && $0.stream == stream }) else { return nil }
        // An older cache can contain both the full theme and a shorter one
        // founded on the same episode. Recheck this file's audio before using
        // its inset; another episode's timings alone cannot establish its cut.
        if kind == .intro, best.1.length < IntroDetection.shortOpening.lowerBound,
           templates.contains(where: { member.checkedLongerTemplates?.contains($0.id) != true && $0.extendsOpening(in: best.0) }) { return nil }
        library.markUsed(best.0)
        let audio = member.interval
        if let visual = member.playbackInterval, visual.isValid(duration: member.duration), visual.agrees(with: audio) {
            return IntroSkipTiming(interval: visual, fingerprintStart: audio.start, kind: kind)
        }
        return IntroSkipTiming(interval: audio, fingerprintStart: audio.start, kind: kind)
    }
    func compactMatch(_ snapshot: IntroFingerprintSnapshot, liveFiles: [String: IntroMediaIdentity]) -> (IntroFingerprintTemplate, IntroInterval)? {
        compactMatch(snapshot, templates: usableTemplates(kind: snapshot.kind, liveFiles: liveFiles))
    }
    func usableTemplates(kind: EpisodeSegmentKind, liveFiles: [String: IntroMediaIdentity]) -> [IntroFingerprintTemplate] {
        library.templates(kind: kind).filter { usable($0, liveFiles: liveFiles) }
    }
    func compactMatch(_ snapshot: IntroFingerprintSnapshot, templates: [IntroFingerprintTemplate]) -> (IntroFingerprintTemplate, IntroInterval)? {
        let matches = templates.compactMap { template in
            template.match(snapshot).map { (template, $0) }
        }
        return preferredMatch(matches, kind: snapshot.kind)
    }
    func attach(_ snapshot: IntroFingerprintSnapshot, interval: IntroInterval, to template: IntroFingerprintTemplate,
                playbackInterval: IntroInterval? = nil, checkedLongerTemplates: Set<UUID>? = nil, lastUsed: Date? = nil) throws {
        try IntroCacheStorage.synchronized {
            var updated = template
            if let index = updated.members.firstIndex(where: { $0.identity == snapshot.identity && $0.stream == snapshot.stream }) {
                if let checkedLongerTemplates { updated.members[index].checkedLongerTemplates = checkedLongerTemplates }
            } else {
                var member = IntroFingerprintMember(snapshot, interval: interval, playbackInterval: playbackInterval)
                member.checkedLongerTemplates = checkedLongerTemplates
                updated.members.append(member)
            }
            if try library.saveTemplate(updated, lastUsed: lastUsed) {
                library.remove(snapshot); removeRawFingerprint(snapshot)
            }
        }
    }
    /// Only discard full windows once the shared replacement is durably written.
    @discardableResult
    func compact(_ primary: IntroFingerprintSnapshot, confirmation: IntroFingerprintConfirmation,
                 playbackInterval: IntroInterval? = nil, lastUsed: Date? = nil, shouldContinue: () -> Bool = { true }) throws -> Bool {
        let kind = primary.kind, start = kind.scanStart(duration: primary.duration)
        var members = [IntroFingerprintMember(primary, interval: confirmation.interval, playbackInterval: playbackInterval)]
        var sources = [primary]
        for reference in confirmation.supporting {
            let referenceStart = kind.scanStart(duration: reference.duration)
            let ends = kind == .outro ? (reference.duration - referenceStart, primary.duration - start) : nil
            let ranges = confirmation.referenceIntervals[reference.identity.path].map { [$0] }
                ?? IntroDetection.matches(reference.words, primary.words, kind: kind, endTimes: ends)
            guard ranges.count == 1 else { continue }
            let interval = IntroInterval(start: ranges[0].start + referenceStart, end: min(reference.duration, ranges[0].end + referenceStart))
            guard interval.isValid(duration: reference.duration), kind == .outro || interval.start < reference.duration / 2 else { continue }
            members.append(.init(reference, interval: interval)); sources.append(reference)
        }
        let required = confirmation.strongPair ? 2 : 3
        guard members.count >= required else { return false }
        let live = Dictionary(sources.map { ($0.identity.path, $0.identity) }, uniquingKeysWith: { a, _ in a })
        // A reference may already belong to a shared theme but have needed fresh
        // decoding for this comparison. Reuse that theme rather than storing a
        // second copy merely because the new encoding matched its other evidence.
        if var existing = library.templates(kind: kind).first(where: { template in
            usable(template, liveFiles: live) && members.contains { member in
                template.members.contains { $0.identity == member.identity && $0.stream == member.stream &&
                    abs($0.interval.start - member.interval.start) <= 3 && abs($0.interval.end - member.interval.end) <= 3 }
            }
        }) {
            for member in members where !existing.members.contains(where: { $0.identity == member.identity && $0.stream == member.stream }) {
                existing.members.append(member)
            }
            let saved = try IntroCacheStorage.synchronized {
                let recency = lastUsed.map { max($0, library.templateRecency(existing)) }
                guard try library.saveTemplate(existing, lastUsed: recency) else { return false }
                for snapshot in sources { library.remove(snapshot); removeRawFingerprint(snapshot) }
                return true
            }
            if saved { compactMatchingObservations(kind: kind, shouldContinue: shouldContinue) }
            return saved
        }
        let lower = max(0, Int(floor((confirmation.interval.start - start - IntroDetection.delay / 2 - 15) / IntroDetection.step)))
        let upper = min(primary.words.count, Int(ceil((confirmation.interval.end - start - IntroDetection.delay / 2 + 15) / IntroDetection.step)))
        guard lower < upper else { return false }
        let template = IntroFingerprintTemplate(id: UUID(), kind: kind, words: Array(primary.words[lower..<upper]),
            offset: start + Double(lower) * IntroDetection.step, requiredEvidence: required, members: members)
        let saved = try IntroCacheStorage.synchronized {
            guard try library.saveTemplate(template, lastUsed: lastUsed) else { return false }
            for snapshot in sources { library.remove(snapshot); removeRawFingerprint(snapshot) }
            return true
        }
        if saved { compactMatchingObservations(kind: kind, shouldContinue: shouldContinue) }
        return saved
    }

    /// A newly learned theme also resolves older observations, without waiting
    /// for each episode to be opened again. This never creates new evidence.
    func compactMatchingObservations(kind: EpisodeSegmentKind, shouldContinue: () -> Bool) {
        for snapshot in library.references(for: nil, kind: kind) {
            guard shouldContinue() else { return }
            guard override(for: snapshot.identity, kind: kind)?.source != .dismissed else { continue }
            let current = IntroMediaIdentity(url: URL(fileURLWithPath: snapshot.identity.path))
            guard current == nil || current == snapshot.identity,
                  let (template, interval) = compactMatch(snapshot, liveFiles: current.map { [snapshot.identity.path: $0] } ?? [:]) else { continue }
            let recency = max(library.observationRecency(snapshot), library.templateRecency(template))
            try? attach(snapshot, interval: interval, to: template, lastUsed: recency)
        }
    }

    /// Upgrade existing observations without decoding video or trusting names.
    /// Interruptions leave remaining windows intact; the next run resumes them.
    @discardableResult
    public func compactStoredFingerprints(shouldContinue: () -> Bool = { true }) -> Bool {
        let marker = storage.directory.appendingPathComponent(".compact-templates-v1")
        if FileManager.default.fileExists(atPath: marker.path) { return true }
        for kind in EpisodeSegmentKind.allCases {
            let snapshots = Array(library.references(for: nil, kind: kind))
            let live = Dictionary(snapshots.compactMap { snapshot -> (String, IntroMediaIdentity)? in
                IntroMediaIdentity(url: URL(fileURLWithPath: snapshot.identity.path)).map { (snapshot.identity.path, $0) }
            }, uniquingKeysWith: { a, _ in a })
            let eligible = snapshots.filter { override(for: $0.identity, kind: kind)?.source != .dismissed &&
                (live[$0.identity.path] == nil || live[$0.identity.path] == $0.identity) }
            for primary in eligible {
                guard shouldContinue() else { return false }
                // It may already have been compacted as another episode's evidence.
                guard library.fingerprintWithoutTouch(primary) else { continue }
                removeRawFingerprint(primary)
                let recency = library.observationRecency(primary)
                if let (template, interval) = compactMatch(primary, liveFiles: live) {
                    do { try attach(primary, interval: interval, to: template, lastUsed: max(recency, library.templateRecency(template))) }
                    catch { return false }
                    continue
                }
                var consensus = IntroFingerprintConsensus(primary)
                // Prefer complete versions over shorter shared portions when
                // upgrading an entire library, rather than filesystem order.
                var ranked: [(IntroFingerprintSnapshot, Double)] = []
                for reference in eligible where reference.identity != primary.identity {
                    guard shouldContinue() else { return false }
                    guard reference.accepts(language: primary.language, ordinal: primary.audioOrdinal) else { continue }
                    let ends = kind == .outro ? (primary.duration - kind.scanStart(duration: primary.duration),
                        reference.duration - kind.scanStart(duration: reference.duration)) : nil
                    let ranges = IntroDetection.matches(primary.words, reference.words, kind: kind, endTimes: ends)
                    if ranges.count == 1 { ranked.append((reference, ranges[0].end - ranges[0].start)) }
                }
                for (reference, _) in ranked.sorted(by: { $0.1 > $1.1 }) {
                    guard shouldContinue() else { return false }
                    if let confirmed = consensus.consider(reference) {
                        let lastUsed = ([primary] + confirmed.supporting).map { library.observationRecency($0) }.max() ?? recency
                        do { _ = try compact(primary, confirmation: confirmed, lastUsed: lastUsed, shouldContinue: shouldContinue) }
                        catch { return false }
                        break
                    }
                }
            }
        }
        try? Data().write(to: marker, options: .atomic)
        return true
    }
}
