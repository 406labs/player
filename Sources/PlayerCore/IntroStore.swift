import Foundation
import CryptoKit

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
    public init(interval: IntroInterval?, source: Source, references: [IntroMediaIdentity] = []) {
        self.interval = interval; self.source = source; self.references = references
    }
}

/// Intro data is local-only. Existing playback records and source files are untouched.
public final class IntroStore {
    private let directory: URL
    public init(directory: URL? = nil) {
        self.directory = directory ?? FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Player/Intros", isDirectory: true)
    }
    private func url(_ identity: IntroMediaIdentity, _ kind: String) -> URL {
        let encoder = JSONEncoder(); encoder.outputFormatting = [.sortedKeys]
        let bytes = (try? encoder.encode(identity)) ?? Data()
        let key = SHA256.hash(data: bytes + Data(kind.utf8)).map { String(format: "%02x", $0) }.joined()
        return directory.appendingPathComponent(key + ".json")
    }
    private func read<T: Decodable>(_ type: T.Type, identity: IntroMediaIdentity, kind: String) -> T? {
        guard let data = try? Data(contentsOf: url(identity, kind)), data.count < 1_048_576 else { return nil }
        return try? JSONDecoder().decode(type, from: data)
    }
    private func write<T: Encodable>(_ value: T, identity: IntroMediaIdentity, kind: String) throws {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try JSONEncoder().encode(value).write(to: url(identity, kind), options: .atomic)
    }
    public func override(for identity: IntroMediaIdentity, kind: EpisodeSegmentKind = .intro) -> IntroRecord? {
        read(IntroRecord.self, identity: identity, kind: kind == .intro ? "override-v1" : "outro-override-v1")
    }
    public func saveOverride(_ record: IntroRecord, for identity: IntroMediaIdentity, kind: EpisodeSegmentKind = .intro) throws {
        try write(record, identity: identity, kind: kind == .intro ? "override-v1" : "outro-override-v1")
    }
    public func clearOverride(for identity: IntroMediaIdentity, kind: EpisodeSegmentKind = .intro) throws {
        let file = url(identity, kind == .intro ? "override-v1" : "outro-override-v1")
        if FileManager.default.fileExists(atPath: file.path) { try FileManager.default.removeItem(at: file) }
    }
    public func detection(for identity: IntroMediaIdentity, track: String, kind: EpisodeSegmentKind = .intro) -> IntroRecord? {
        guard let record = read(IntroRecord.self, identity: identity, kind: (kind == .intro ? "detected-v1-" : "outro-detected-v1-") + track),
              record.references.count >= 2, record.references.allSatisfy(\.isCurrent) else { return nil }
        return record
    }
    public func saveDetection(_ record: IntroRecord, for identity: IntroMediaIdentity, track: String, kind: EpisodeSegmentKind = .intro) throws {
        try write(record, identity: identity, kind: (kind == .intro ? "detected-v1-" : "outro-detected-v1-") + track)
    }
    public func fingerprint(for identity: IntroMediaIdentity, stream: Int, kind: EpisodeSegmentKind = .intro, start: Double = 0) -> [UInt32]? {
        read([UInt32].self, identity: identity, kind: kind == .intro ? "chromaprint2-900-v1-\(stream)" : "chromaprint2-outro-600-v1-\(start)-\(stream)")
    }
    public func saveFingerprint(_ words: [UInt32], for identity: IntroMediaIdentity, stream: Int, kind: EpisodeSegmentKind = .intro, start: Double = 0) throws {
        try write(words, identity: identity, kind: kind == .intro ? "chromaprint2-900-v1-\(stream)" : "chromaprint2-outro-600-v1-\(start)-\(stream)")
    }
}
