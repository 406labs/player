import Foundation
#if canImport(CryptoKit)
import CryptoKit
#else
import Crypto
#endif

/// A bounded audio window, retained independently of the original media file.
/// Unmatched windows are observations, not confirmed intro/outro timings.
public struct IntroFingerprintSnapshot: Codable {
    public let group: String
    public let episode: Int
    public let kind: EpisodeSegmentKind
    public let identity: IntroMediaIdentity
    public let stream: Int
    public let audioOrdinal: Int
    public let audioTrackCount: Int
    public let language: String?
    public let duration: Double
    public let words: [UInt32]

    public init(episode: IntroEpisode?, kind: EpisodeSegmentKind, identity: IntroMediaIdentity, stream: Int,
                audioOrdinal: Int, audioTrackCount: Int, language: String?, duration: Double, words: [UInt32]) {
        group = episode?.group ?? ""; self.episode = episode?.number ?? 0; self.kind = kind; self.identity = identity
        self.stream = stream; self.audioOrdinal = audioOrdinal; self.audioTrackCount = audioTrackCount
        self.language = language; self.duration = duration; self.words = words
    }
    public var fingerprintID: String {
        words.withUnsafeBytes { SHA256.hash(data: Data($0)).map { String(format: "%02x", $0) }.joined() }
    }
    public static func normalizedLanguage(_ language: String?) -> String {
        let value = language?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() ?? ""
        return ["", "und", "unknown"].contains(value) ? "" : value
    }
    // mpv and FFprobe may use different ISO codes for the same track. Keep
    // normalizedLanguage unchanged for existing fingerprint filenames.
    static func matchingLanguage(_ language: String?) -> String {
        let tag = normalizedLanguage(language)
        guard tag.count == 3 else { return tag }
        return TrackPreference.normalizedLanguage(tag) ?? tag
    }
    public func accepts(language: String?, ordinal: Int) -> Bool {
        let requested = Self.matchingLanguage(language), stored = Self.matchingLanguage(self.language)
        if requested.isEmpty { return audioOrdinal == ordinal }
        if stored.isEmpty { return audioTrackCount == 1 }
        return requested == stored && (audioTrackCount == 1 || audioOrdinal == ordinal)
    }
    var isValid: Bool {
        duration.isFinite && duration > 0 && episode >= 0 && stream >= 0 && audioOrdinal >= 0 &&
        audioTrackCount > audioOrdinal && words.count > 180 &&
        words.count <= Int(kind.scanSeconds / IntroDetection.step) + 32
    }
}

public final class IntroFingerprintLibrary {
    let directory: URL
    let storage: IntroCacheStorage
    public init(directory: URL, storage: IntroCacheStorage? = nil) {
        self.directory = directory
        self.storage = storage ?? IntroCacheStorage(directory: directory.deletingLastPathComponent())
    }
    static func decode(_ data: Data) -> IntroFingerprintSnapshot? {
        (try? PropertyListDecoder().decode(IntroFingerprintSnapshot.self, from: data)) ??
        (try? JSONDecoder().decode(IntroFingerprintSnapshot.self, from: data))
    }
    private func hash(_ text: String) -> String {
        SHA256.hash(data: Data(text.utf8)).map { String(format: "%02x", $0) }.joined()
    }
    private func folder(group: String, kind: EpisodeSegmentKind) -> URL {
        directory.appendingPathComponent(hash(group)).appendingPathComponent(kind.rawValue)
    }
    private func url(_ snapshot: IntroFingerprintSnapshot) -> URL {
        let track = "\(snapshot.audioOrdinal)|\(IntroFingerprintSnapshot.normalizedLanguage(snapshot.language))"
        return folder(group: snapshot.group, kind: snapshot.kind)
            .appendingPathComponent("\(snapshot.episode)-\(hash(snapshot.identity.path))-\(hash(track)).plist")
    }
    private func legacyURLs(_ snapshot: IntroFingerprintSnapshot) -> [URL] {
        let track = "\(snapshot.audioOrdinal)|\(IntroFingerprintSnapshot.normalizedLanguage(snapshot.language))"
        let base = folder(group: snapshot.group, kind: snapshot.kind).appendingPathComponent("\(snapshot.episode)-\(hash(track))")
        return [base.appendingPathExtension("plist"), base.appendingPathExtension("json"),
                url(snapshot).deletingPathExtension().appendingPathExtension("json")]
    }
    public func save(_ snapshot: IntroFingerprintSnapshot) throws {
        guard snapshot.isValid else { return }
        try IntroCacheStorage.synchronized {
            let encoder = PropertyListEncoder(); encoder.outputFormat = .binary
            try storage.write(encoder.encode(snapshot), to: url(snapshot))
            for file in legacyURLs(snapshot) {
                if let old = read(file), old.identity.path == snapshot.identity.path {
                    try? FileManager.default.removeItem(at: file)
                }
            }
        }
    }
    public func markUsed(_ snapshot: IntroFingerprintSnapshot) {
        for file in [url(snapshot)] + legacyURLs(snapshot) {
            if let saved = read(file), saved.identity == snapshot.identity { storage.touch(file) }
        }
    }
    func fingerprintWithoutTouch(_ snapshot: IntroFingerprintSnapshot) -> Bool {
        ([url(snapshot)] + legacyURLs(snapshot)).contains { read($0)?.identity == snapshot.identity }
    }
    func observationRecency(_ snapshot: IntroFingerprintSnapshot) -> Date {
        ([url(snapshot)] + legacyURLs(snapshot)).compactMap {
            (try? FileManager.default.attributesOfItem(atPath: $0.path)[.modificationDate]) as? Date
        }.max() ?? .distantPast
    }
    public func remove(_ snapshot: IntroFingerprintSnapshot) {
        for file in [url(snapshot)] + legacyURLs(snapshot) {
            if let saved = read(file), saved.identity == snapshot.identity { try? FileManager.default.removeItem(at: file) }
        }
    }
    public func remove(identity: IntroMediaIdentity, kind: EpisodeSegmentKind) {
        let episode = IntroEpisode(filename: URL(fileURLWithPath: identity.path).lastPathComponent)
        let files = (try? FileManager.default.contentsOfDirectory(at: folder(group: episode?.group ?? "", kind: kind),
                                                                 includingPropertiesForKeys: [.fileSizeKey])) ?? []
        for file in files where file.lastPathComponent.hasPrefix("\(episode?.number ?? 0)-") {
            if let snapshot = read(file), snapshot.identity.path == identity.path { remove(snapshot) }
        }
    }
    private func read(_ file: URL) -> IntroFingerprintSnapshot? {
        guard let size = try? file.resourceValues(forKeys: [.fileSizeKey]).fileSize, size <= 524_288,
              let data = try? Data(contentsOf: file), let snapshot = Self.decode(data), snapshot.isValid else { return nil }
        return snapshot
    }
    /// Names prioritize likely neighbors; every retained recording remains eligible.
    /// Reads are lazy and do not touch source media or refresh cache recency.
    public func references(for episode: IntroEpisode?, kind: EpisodeSegmentKind) -> AnySequence<IntroFingerprintSnapshot> {
        let preferred = episode.map { folder(group: $0.group, kind: kind) }
        let files = FileManager.default.enumerator(at: directory, includingPropertiesForKeys: [.fileSizeKey, .contentModificationDateKey])
        let ordered = (files?.compactMap { $0 as? URL } ?? []).filter {
            !$0.path.contains("/Templates-v1/") && ["json", "plist"].contains($0.pathExtension) && $0.deletingLastPathComponent().lastPathComponent == kind.rawValue
        }.sorted { a, b in
            let aPreferred = a.deletingLastPathComponent() == preferred, bPreferred = b.deletingLastPathComponent() == preferred
            if aPreferred != bPreferred { return aPreferred }
            if aPreferred, let episode {
                let aNumber = Int(a.lastPathComponent.split(separator: "-")[0]) ?? 0
                let bNumber = Int(b.lastPathComponent.split(separator: "-")[0]) ?? 0
                let aDistance = abs(aNumber - episode.number), bDistance = abs(bNumber - episode.number)
                if aDistance != bDistance { return aDistance < bDistance }
            }
            return a.path < b.path
        }
        return AnySequence(ordered.lazy.compactMap { file in
            guard let snapshot = self.read(file), snapshot.kind == kind else { return nil }
            return snapshot
        })
    }
    public func fingerprint(for identity: IntroMediaIdentity, stream: Int, kind: EpisodeSegmentKind) -> [UInt32]? {
        let episode = IntroEpisode(filename: URL(fileURLWithPath: identity.path).lastPathComponent)
        guard let files = try? FileManager.default.contentsOfDirectory(at: folder(group: episode?.group ?? "", kind: kind), includingPropertiesForKeys: [.fileSizeKey]) else { return nil }
        for file in files where file.lastPathComponent.hasPrefix("\(episode?.number ?? 0)-") {
            guard let size = try? file.resourceValues(forKeys: [.fileSizeKey]).fileSize, size <= 524_288,
                  let data = try? Data(contentsOf: file), let snapshot = Self.decode(data), snapshot.isValid,
                  snapshot.identity == identity, snapshot.stream == stream, snapshot.kind == kind else { continue }
            storage.touch(file)
            return snapshot.words
        }
        return nil
    }
}
