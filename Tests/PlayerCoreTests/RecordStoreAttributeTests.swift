// The rename from the old attribute only ever happened on macOS; Linux has no legacy name.
#if os(macOS)
import Darwin
import Foundation
import Testing
@testable import PlayerCore

/// The names are spelled out so these tests also pin what is written to users' media files.
struct RecordStoreAttributeTests {
    private let current = "com.406labs.player.playback"
    private let legacy = "com.carlos.player.playback"

    private func makeFixture() throws -> (directory: URL, media: URL) {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let media = directory.appendingPathComponent("Episode.mkv")
        try Data("fixture".utf8).write(to: media)
        return (directory, media)
    }

    /// A store with an empty local directory, like Player on another Mac, can only use the file's attributes.
    private func freshStore(in directory: URL) -> RecordStore {
        RecordStore(directory: directory.appendingPathComponent("records-\(UUID().uuidString)"))
    }

    private func record(at position: Double) -> PlaybackRecord {
        var record = PlaybackRecord(); record.position = position; record.duration = 100
        return record
    }

    private func setAttribute(_ name: String, to record: PlaybackRecord, on file: URL) throws {
        let data = try JSONEncoder().encode(record)
        let result = data.withUnsafeBytes { setxattr(file.path, name, $0.baseAddress, data.count, 0, 0) }
        try #require(result == 0)
    }

    private func hasAttribute(_ name: String, on file: URL) -> Bool {
        getxattr(file.path, name, nil, 0, 0, 0) >= 0
    }

    @Test func fileWithOnlyTheOldAttributeStillResumesAndMovesToTheNewNameOnSave() throws {
        let (directory, media) = try makeFixture()
        defer { try? FileManager.default.removeItem(at: directory) }
        try setAttribute(legacy, to: record(at: 42), on: media)
        let store = freshStore(in: directory)
        #expect(store.load(for: media) == record(at: 42))

        #expect(try store.save(record(at: 50), for: media))
        #expect(hasAttribute(current, on: media))
        #expect(!hasAttribute(legacy, on: media))
        #expect(freshStore(in: directory).load(for: media) == record(at: 50))
    }

    @Test func fileWithOnlyTheNewAttributeResumes() throws {
        let (directory, media) = try makeFixture()
        defer { try? FileManager.default.removeItem(at: directory) }
        try setAttribute(current, to: record(at: 17), on: media)
        #expect(freshStore(in: directory).load(for: media) == record(at: 17))
    }

    @Test func newAttributeWinsWhenBothArePresent() throws {
        let (directory, media) = try makeFixture()
        defer { try? FileManager.default.removeItem(at: directory) }
        try setAttribute(legacy, to: record(at: 10), on: media)
        try setAttribute(current, to: record(at: 80), on: media)
        #expect(freshStore(in: directory).load(for: media) == record(at: 80))
    }

    @Test func savingWritesOnlyTheNewAttribute() throws {
        let (directory, media) = try makeFixture()
        defer { try? FileManager.default.removeItem(at: directory) }
        #expect(try freshStore(in: directory).save(record(at: 33), for: media))
        #expect(hasAttribute(current, on: media))
        #expect(!hasAttribute(legacy, on: media))
    }

    @Test func failedAttributeWriteKeepsTheLocalCopyAndTheOldAttribute() throws {
        let (directory, media) = try makeFixture()
        defer { try? FileManager.default.removeItem(at: directory) }
        try setAttribute(legacy, to: record(at: 42), on: media)
        // Without write permission the kernel rejects attribute changes, as on a read-only volume.
        try FileManager.default.setAttributes([.posixPermissions: 0o444], ofItemAtPath: media.path)
        defer { try? FileManager.default.setAttributes([.posixPermissions: 0o644], ofItemAtPath: media.path) }

        let store = freshStore(in: directory)
        #expect(try store.save(record(at: 60), for: media) == false)
        #expect(store.load(for: media) == record(at: 60))
        #expect(!hasAttribute(current, on: media))
        #expect(freshStore(in: directory).load(for: media) == record(at: 42))
    }

    @Test func oversizedRecordStaysLocalAndKeepsTheOldAttribute() throws {
        let (directory, media) = try makeFixture()
        defer { try? FileManager.default.removeItem(at: directory) }
        try setAttribute(legacy, to: record(at: 42), on: media)
        // The file stays writable, so this also fails if the old attribute were removed without a new one.
        var oversized = record(at: 60)
        oversized.externalSubtitles = [String(repeating: "x", count: 1_048_576)]

        let store = freshStore(in: directory)
        #expect(try store.save(oversized, for: media) == false)
        #expect(store.load(for: media) == oversized)
        #expect(!hasAttribute(current, on: media))
        #expect(freshStore(in: directory).load(for: media) == record(at: 42))
    }
}
#endif
