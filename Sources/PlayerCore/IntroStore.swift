import Foundation
#if canImport(CryptoKit)
import CryptoKit
#else
import Crypto
#endif

public struct IntroMediaIdentity: Codable, Equatable, Sendable {
    public let path: String
    public let size: Int
    public let modified: Date
    public let fileNumber: UInt64
    public init?(url: URL) {
        // URL.resourceValues can return cached metadata after a file replacement.
        guard url.isFileURL, let values = try? FileManager.default.attributesOfItem(atPath: url.path),
              values[.type] as? FileAttributeType == .typeRegular,
              let size = values[.size] as? NSNumber, let modified = values[.modificationDate] as? Date else { return nil }
        path = url.standardizedFileURL.resolvingSymlinksInPath().path; self.size = size.intValue; self.modified = modified
        fileNumber = (values[.systemFileNumber] as? NSNumber)?.uint64Value ?? 0
    }
    public var isCurrent: Bool { IntroMediaIdentity(url: URL(fileURLWithPath: path)) == self }
}

public struct IntroRecord: Codable, Equatable, Sendable {
    // Keep legacy manual records decodable; playback now only uses automatic
    // detections and explicit dismissals.
    public enum Source: String, Codable, Sendable { case manual, audio, dismissed }
    public let interval: IntroInterval?
    public let source: Source
    public let references: [IntroMediaIdentity]
    public let strongPair: Bool?
    public let fingerprintStart: Double?
    public init(interval: IntroInterval?, source: Source, references: [IntroMediaIdentity] = [], strongPair: Bool? = nil,
                fingerprintStart: Double? = nil) {
        self.interval = interval; self.source = source; self.references = references
        self.strongPair = strongPair; self.fingerprintStart = fingerprintStart
    }

    func skipTiming(for kind: EpisodeSegmentKind) -> IntroSkipTiming? {
        guard let interval else { return nil }
        // Older track records stored only the final interval. Audio starts
        // lie on the fingerprint grid; visual offsets are in eighths of a second.
        let index = (interval.start - IntroDetection.delay / 2) / IntroDetection.step
        let legacyAudioStart = abs(index - index.rounded()) < 0.000001 ? interval.start : nil
        return IntroSkipTiming(interval: interval, fingerprintStart: fingerprintStart ?? legacyAudioStart, kind: kind)
    }
}

/// Intro data is local-only. Existing playback records and source files are untouched.
public final class IntroStore {
    private let directory: URL
    public let storage: IntroCacheStorage
    public var library: IntroFingerprintLibrary { IntroFingerprintLibrary(directory: directory.appendingPathComponent("Library-v1"), storage: storage) }
    public init(directory: URL? = nil, maximumBytes: Int? = nil) {
        self.directory = directory ?? IntroCacheStorage.defaultDirectory
        storage = IntroCacheStorage(directory: self.directory, maximumBytes: maximumBytes)
    }
    private func url(_ identity: IntroMediaIdentity, _ kind: String) -> URL {
        let encoder = JSONEncoder(); encoder.outputFormatting = [.sortedKeys]
        let bytes = (try? encoder.encode(identity)) ?? Data()
        let key = SHA256.hash(data: bytes + Data(kind.utf8)).map { String(format: "%02x", $0) }.joined()
        return directory.appendingPathComponent(key + ".json")
    }
    private func read<T: Decodable>(_ type: T.Type, identity: IntroMediaIdentity, kind: String, markUsed: Bool = false) -> T? {
        guard let data = try? Data(contentsOf: url(identity, kind)), data.count < 1_048_576 else { return nil }
        guard let value = try? JSONDecoder().decode(type, from: data) else { return nil }
        if markUsed { storage.touch(url(identity, kind)) }
        return value
    }
    private func write<T: Encodable>(_ value: T, identity: IntroMediaIdentity, kind: String) throws {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let data = try JSONEncoder().encode(value)
        if kind.contains("override-v1") {
            // User actions stay independent of background cache maintenance.
            try data.write(to: url(identity, kind), options: .atomic)
        } else {
            try storage.write(data, to: url(identity, kind))
        }
    }
    public func override(for identity: IntroMediaIdentity, kind: EpisodeSegmentKind = .intro) -> IntroRecord? {
        read(IntroRecord.self, identity: identity, kind: kind == .intro ? "override-v1" : "outro-override-v1")
    }
    public func saveOverride(_ record: IntroRecord, for identity: IntroMediaIdentity, kind: EpisodeSegmentKind = .intro) throws {
        try write(record, identity: identity, kind: kind == .intro ? "override-v1" : "outro-override-v1")
        if record.source == .dismissed {
            library.remove(identity: identity, kind: kind)
        }
    }
    public func clearOverride(for identity: IntroMediaIdentity, kind: EpisodeSegmentKind = .intro) throws {
        let file = url(identity, kind == .intro ? "override-v1" : "outro-override-v1")
        if FileManager.default.fileExists(atPath: file.path) { try FileManager.default.removeItem(at: file) }
    }
    public func detection(for identity: IntroMediaIdentity, track: String, kind: EpisodeSegmentKind = .intro) -> IntroRecord? {
        guard let record = read(IntroRecord.self, identity: identity, kind: (kind == .intro ? "detected-v1-" : "outro-detected-v1-") + track),
              record.references.count >= (record.strongPair == true ? 1 : 2),
              record.references.allSatisfy({ $0.isCurrent && self.override(for: $0, kind: kind)?.source != .dismissed }) else { return nil }
        storage.touch(url(identity, (kind == .intro ? "detected-v1-" : "outro-detected-v1-") + track))
        return record
    }
    public func saveDetection(_ record: IntroRecord, for identity: IntroMediaIdentity, track: String, kind: EpisodeSegmentKind = .intro) throws {
        try write(record, identity: identity, kind: (kind == .intro ? "detected-v1-" : "outro-detected-v1-") + track)
    }
    public func fingerprint(for identity: IntroMediaIdentity, stream: Int, kind: EpisodeSegmentKind = .intro, start: Double = 0) -> [UInt32]? {
        library.fingerprint(for: identity, stream: stream, kind: kind) ??
        read([UInt32].self, identity: identity, kind: kind == .intro ? "chromaprint2-900-v1-\(stream)" : "chromaprint2-outro-600-v1-\(start)-\(stream)", markUsed: true)
    }
    public func saveFingerprint(_ words: [UInt32], for identity: IntroMediaIdentity, stream: Int, kind: EpisodeSegmentKind = .intro, start: Double = 0) throws {
        try write(words, identity: identity, kind: kind == .intro ? "chromaprint2-900-v1-\(stream)" : "chromaprint2-outro-600-v1-\(start)-\(stream)")
    }
    public func saveObservation(_ snapshot: IntroFingerprintSnapshot) throws {
        if knownCompactMatch(identity: snapshot.identity, stream: snapshot.stream, kind: snapshot.kind,
                             language: snapshot.language, ordinal: snapshot.audioOrdinal,
                             liveFiles: [snapshot.identity.path: snapshot.identity]) != nil {
            library.remove(snapshot); removeRawFingerprint(snapshot)
            return
        }
        try library.save(snapshot)
        removeRawFingerprint(snapshot)
    }
    func removeRawFingerprint(_ snapshot: IntroFingerprintSnapshot) {
        let key = snapshot.kind == .intro ? "chromaprint2-900-v1-\(snapshot.stream)"
            : "chromaprint2-outro-600-v1-\(snapshot.kind.scanStart(duration: snapshot.duration))-\(snapshot.stream)"
        try? FileManager.default.removeItem(at: url(snapshot.identity, key))
    }
}
