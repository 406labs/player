import Foundation
import Testing
@testable import PlayerCore

struct ExtendedAttributesTests {
    /// Linux only allows unprivileged attributes in the `user.` namespace.
    private let name = "user.player.test"

    private func withFile(_ body: (URL) throws -> Void) throws {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: directory) }
        let file = directory.appendingPathComponent("media.mkv")
        try Data([1, 2, 3]).write(to: file)
        try body(file)
    }

    @Test func roundTripsBytes() throws {
        try withFile { file throws in
            let payload = Data("{\"position\":750}".utf8)
            try #require(ExtendedAttributes.write(payload, named: name, at: file.path),
                         "The temporary filesystem must support user extended attributes")
            #expect(ExtendedAttributes.read(name, at: file.path) == payload)
            #expect(try ExtendedAttributes.readIfPresent(name, at: file.path) == payload)
        }
    }

    @Test func missingAttributeIsNilNotAnError() throws {
        try withFile { file throws in
            #expect(ExtendedAttributes.read(name, at: file.path) == nil)
            #expect(try ExtendedAttributes.readIfPresent(name, at: file.path) == nil)
        }
    }

    @Test func recordStoreUsesTheInjectedAttributeAndKeepsItsLocalCopy() throws {
        try withFile { file throws in
            let directory = file.deletingLastPathComponent().appendingPathComponent("records")
            var record = PlaybackRecord()
            record.position = 750
            record.duration = 1_400
            let store = RecordStore(directory: directory, attribute: name)
            #expect(try store.save(record, for: file))
            let attribute = try #require(ExtendedAttributes.read(name, at: file.path))
            #expect(try JSONDecoder().decode(PlaybackRecord.self, from: attribute).position == 750)
            #expect(RecordStore(directory: directory, attribute: name).load(for: file).position == 750)

            // The local copy still restores progress when the attribute is gone.
            try FileManager.default.removeItem(at: file)
            try Data([1, 2, 3]).write(to: file)
            #expect(ExtendedAttributes.read(name, at: file.path) == nil)
            #expect(RecordStore(directory: directory, attribute: name).load(for: file).position == 750)
        }
    }

    @Test func recordStoreFallsBackToTheAttributeWithoutALocalCopy() throws {
        try withFile { file throws in
            var record = PlaybackRecord()
            record.position = 42
            record.duration = 100
            let first = file.deletingLastPathComponent().appendingPathComponent("first")
            #expect(try RecordStore(directory: first, attribute: name).save(record, for: file))
            let elsewhere = file.deletingLastPathComponent().appendingPathComponent("elsewhere")
            #expect(RecordStore(directory: elsewhere, attribute: name).load(for: file).position == 42)
        }
    }
}
