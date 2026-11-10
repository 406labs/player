import Foundation
import CryptoKit
import Darwin

/// The file attribute travels with Finder moves; a local copy covers read-only volumes.
public final class RecordStore {
    private let directory: URL
    private let attribute = "com.carlos.player.playback"
    public init(directory: URL? = nil) {
        self.directory = directory ?? FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Player/Playback", isDirectory: true)
    }

    private func recordURL(for media: URL) -> URL {
        let values = try? media.resourceValues(forKeys: [.fileResourceIdentifierKey, .volumeIdentifierKey])
        let identity: String
        if let file = values?.fileResourceIdentifier, let volume = values?.volumeIdentifier {
            identity = "\(volume):\(file)"
        } else { identity = media.standardizedFileURL.path }
        let key = SHA256.hash(data: Data(identity.utf8)).map { String(format: "%02x", $0) }.joined()
        return directory.appendingPathComponent(key).appendingPathExtension("json")
    }

    public func load(for media: URL) -> PlaybackRecord {
        // Prefer the local copy: the last attribute write might have failed on a read-only volume.
        if let data = try? Data(contentsOf: recordURL(for: media)), let record = decode(data) { return record }
        let size = getxattr(media.path, attribute, nil, 0, 0, 0)
        guard size > 0, size < 1_048_576 else { return PlaybackRecord() }
        var data = Data(count: size)
        let count = data.withUnsafeMutableBytes { getxattr(media.path, attribute, $0.baseAddress, size, 0, 0) }
        guard count == size, let record = decode(data) else { return PlaybackRecord() }
        return record
    }

    private func decode(_ data: Data) -> PlaybackRecord? {
        guard let record = try? JSONDecoder().decode(PlaybackRecord.self, from: data), record.version == 1,
              record.position.isFinite, record.duration.isFinite,
              record.audioDelayByTrack.values.allSatisfy(\.isFinite),
              record.syncByTrack.values.allSatisfy({ $0.offset.isFinite && (0.1...10).contains($0.rate) }) else { return nil }
        return record
    }

    /// Returns false when the local save succeeded but portable metadata is unavailable.
    @discardableResult public func save(_ record: PlaybackRecord, for media: URL) throws -> Bool {
        let data = try JSONEncoder().encode(record)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try data.write(to: recordURL(for: media), options: .atomic)
        return data.withUnsafeBytes { setxattr(media.path, attribute, $0.baseAddress, data.count, 0, 0) } == 0
    }
}
