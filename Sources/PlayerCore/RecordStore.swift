import Foundation
#if canImport(CryptoKit)
import CryptoKit
#else
import Crypto
#endif

/// The file attribute travels with Finder moves; a local copy covers read-only volumes.
public final class RecordStore {
    private let directory: URL
    private let attribute: String
    private let legacyAttribute: String?
    /// Larger attributes are never read back, so they are never written either.
    private let maxAttributeSize = 1_048_576
    /// Linux only allows unprivileged attributes in the `user.` namespace.
    #if os(Linux)
    public static let defaultAttribute = "user.406labs.player.playback"
    /// Linux never stored records under another name.
    public static let defaultLegacyAttribute: String? = nil
    #else
    public static let defaultAttribute = "com.406labs.player.playback"
    /// Still read so files saved under the old name keep resuming, including on other Macs.
    public static let defaultLegacyAttribute: String? = "com.carlos.player.playback"
    #endif
    public init(directory: URL? = nil, attribute: String = RecordStore.defaultAttribute,
                legacyAttribute: String? = RecordStore.defaultLegacyAttribute) {
        self.attribute = attribute
        self.legacyAttribute = legacyAttribute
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
        return readAttribute(attribute, of: media) ?? legacyAttribute.flatMap { readAttribute($0, of: media) } ?? PlaybackRecord()
    }

    private func readAttribute(_ name: String, of media: URL) -> PlaybackRecord? {
        ExtendedAttributes.read(name, at: media.path, maximumSize: maxAttributeSize).flatMap(decode)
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
        guard data.count < maxAttributeSize, ExtendedAttributes.write(data, named: attribute, at: media.path) else { return false }
        // Only drop the old name once the new one holds the record; a failure leaves a stale copy the new name outranks.
        if let legacyAttribute { ExtendedAttributes.remove(legacyAttribute, at: media.path) }
        return true
    }
}
