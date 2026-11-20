import Foundation
import Testing
@testable import PlayerCore

struct IntroCacheStorageTests {
    @Test func oneReferenceCacheRequiresExplicitStrongEvidence() throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        let primary = try snapshot(root, episode: 1), reference = try snapshot(root, episode: 2)
        let interval = IntroInterval(start: 12, end: 102)
        try store.saveDetection(.init(interval: interval, source: .audio, references: [reference.identity]), for: primary.identity, track: "eng")
        #expect(store.detection(for: primary.identity, track: "eng") == nil)
        try store.saveDetection(.init(interval: interval, source: .audio, references: [reference.identity], strongPair: true), for: primary.identity, track: "eng")
        #expect(store.detection(for: primary.identity, track: "eng")?.interval == interval)
        try store.saveOverride(.init(interval: nil, source: .dismissed), for: reference.identity)
        #expect(store.detection(for: primary.identity, track: "eng") == nil)
    }
    @Test func unnamedObservationsCoexistAndDismissalOnlyRemovesTarget() throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"))
        var observations: [IntroFingerprintSnapshot] = []
        for number in 1...2 {
            let original = try snapshot(root, episode: number)
            let media = root.appendingPathComponent("download-\(number).mkv")
            try FileManager.default.moveItem(atPath: original.identity.path, toPath: media.path)
            let observation = IntroFingerprintSnapshot(episode: nil, kind: .intro,
                identity: try #require(IntroMediaIdentity(url: media)), stream: 0, audioOrdinal: 0, audioTrackCount: 1,
                language: "eng", duration: 120, words: original.words)
            try store.saveObservation(observation); observations.append(observation)
        }
        #expect(Array(store.library.references(for: nil, kind: .intro)).count == 2)
        try store.saveOverride(.init(interval: nil, source: .dismissed), for: observations[0].identity)
        #expect(store.fingerprint(for: observations[0].identity, stream: 0) == nil)
        #expect(store.fingerprint(for: observations[1].identity, stream: 0) == observations[1].words)
    }
    private func snapshot(_ root: URL, episode number: Int) throws -> IntroFingerprintSnapshot {
        let media = root.appendingPathComponent("Show S01E\(number).mkv")
        try Data([UInt8(number)]).write(to: media)
        let result = IntroFingerprintSnapshot(episode: try #require(IntroEpisode(filename: media.lastPathComponent)), kind: .intro,
            identity: try #require(IntroMediaIdentity(url: media)), stream: 0, audioOrdinal: 0, audioTrackCount: 1,
            language: "eng", duration: 120, words: (0..<600).map { UInt32($0) &* 2654435761 })
        return result
    }
    private func libraryFile(_ cache: URL, episode: Int) throws -> URL {
        let files = try #require(FileManager.default.enumerator(at: cache, includingPropertiesForKeys: nil))
        return try #require(files.compactMap { $0 as? URL }.first {
            $0.pathExtension == "plist" && $0.lastPathComponent.hasPrefix("\(episode)-")
        })
    }
    @Test func leastRecentlyUsedEvictionSurvivesRelaunchAndPreservesDismissals() throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let cache = root.appendingPathComponent("cache")
        let store = IntroStore(directory: cache)
        let first = try snapshot(root, episode: 1), second = try snapshot(root, episode: 2)
        try store.saveObservation(first)
        try store.saveObservation(second)
        let firstFile = try libraryFile(cache, episode: 1), secondFile = try libraryFile(cache, episode: 2)
        try FileManager.default.setAttributes([.modificationDate: Date(timeIntervalSince1970: 100)], ofItemAtPath: firstFile.path)
        try FileManager.default.setAttributes([.modificationDate: Date(timeIntervalSince1970: 200)], ofItemAtPath: secondFile.path)
        let dismissed = try snapshot(root, episode: 3)
        try store.saveOverride(.init(interval: nil, source: .dismissed), for: dismissed.identity)
        try store.saveFingerprint(first.words, for: dismissed.identity, stream: 1)
        #expect(store.fingerprint(for: first.identity, stream: 0) == first.words)
        #expect(store.fingerprint(for: dismissed.identity, stream: 1) == first.words)
        let secondBytes = try Data(contentsOf: secondFile).count
        let limit = store.storage.usageBytes - secondBytes
        // Fresh objects must retain the last-use ordering; no in-memory LRU state.
        let relaunched = IntroStore(directory: cache, maximumBytes: limit)
        relaunched.storage.enforceLimit()
        #expect(relaunched.storage.usageBytes <= limit)
        #expect(relaunched.fingerprint(for: first.identity, stream: 0) == first.words)
        #expect(relaunched.fingerprint(for: second.identity, stream: 0) == nil)
        #expect(relaunched.fingerprint(for: dismissed.identity, stream: 1) == first.words)
        #expect(relaunched.override(for: dismissed.identity)?.source == .dismissed)
        relaunched.storage.clear()
        #expect(relaunched.storage.usageBytes == 0)
        #expect(relaunched.override(for: dismissed.identity)?.source == .dismissed)
    }
    @Test func referenceUseRefreshesRecencyButMaintenanceAndEnumerationDoNot() throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let cache = root.appendingPathComponent("cache")
        let store = IntroStore(directory: cache)
        let first = try snapshot(root, episode: 1), second = try snapshot(root, episode: 2)
        try store.saveObservation(first); try store.saveObservation(second)
        let firstFile = try libraryFile(cache, episode: 1), secondFile = try libraryFile(cache, episode: 2)
        let old = Date(timeIntervalSince1970: 100)
        for file in [firstFile, secondFile] {
            try FileManager.default.setAttributes([.modificationDate: old], ofItemAtPath: file.path)
        }
        let current = try #require(IntroEpisode(filename: "Show S01E03.mkv"))
        let candidates = Array(store.library.references(for: current, kind: .intro))
        #expect(candidates.count == 2)
        _ = store.storage.usageBytes
        store.storage.enforceLimit()
        for file in [firstFile, secondFile] {
            #expect(try FileManager.default.attributesOfItem(atPath: file.path)[.modificationDate] as? Date == old)
        }
        store.library.markUsed(try #require(candidates.first { $0.episode == 1 }))
        let limit = try Data(contentsOf: firstFile).count
        IntroCacheStorage(directory: cache, maximumBytes: limit).enforceLimit()
        #expect(store.fingerprint(for: first.identity, stream: 0) == first.words)
        #expect(store.fingerprint(for: second.identity, stream: 0) == nil)
    }
    @Test func binaryLibraryReplacesLegacyAndDuplicateCache() throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let cache = root.appendingPathComponent("cache")
        let store = IntroStore(directory: cache)
        let observation = try snapshot(root, episode: 1)
        try store.saveFingerprint(observation.words, for: observation.identity, stream: 0)
        try store.saveObservation(observation)
        let files = try #require(FileManager.default.enumerator(at: cache, includingPropertiesForKeys: nil))
            .compactMap { $0 as? URL }.filter { $0.pathExtension == "plist" }
        let binary = try #require(files.first)
        #expect(files.count == 1)
        #expect(try FileManager.default.contentsOfDirectory(at: cache, includingPropertiesForKeys: nil).filter { $0.pathExtension == "json" }.isEmpty)
        #expect(try Data(contentsOf: binary).count < JSONEncoder().encode(observation).count)
        // Simulate a library created by the earlier JSON version.
        let parts = binary.deletingPathExtension().lastPathComponent.split(separator: "-")
        let legacy = binary.deletingLastPathComponent().appendingPathComponent("\(parts[0])-\(parts[2]).json")
        try JSONEncoder().encode(observation).write(to: legacy)
        try FileManager.default.removeItem(at: binary)
        #expect(store.fingerprint(for: observation.identity, stream: 0) == observation.words)
        try store.saveObservation(observation)
        #expect(!FileManager.default.fileExists(atPath: legacy.path))
        #expect(store.fingerprint(for: observation.identity, stream: 0) == observation.words)
    }
    @Test func rawFingerprintAndValidDetectionHitsRefreshRecency() throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let cache = root.appendingPathComponent("cache"), old = Date(timeIntervalSince1970: 100)
        let store = IntroStore(directory: cache)
        let first = try snapshot(root, episode: 1), second = try snapshot(root, episode: 2)
        try store.saveFingerprint(first.words, for: first.identity, stream: 0)
        let raw = try #require(FileManager.default.contentsOfDirectory(at: cache, includingPropertiesForKeys: nil).first)
        try FileManager.default.setAttributes([.modificationDate: old], ofItemAtPath: raw.path)
        #expect(store.fingerprint(for: first.identity, stream: 0) == first.words)
        #expect(try #require(FileManager.default.attributesOfItem(atPath: raw.path)[.modificationDate] as? Date) > old)

        let record = IntroRecord(interval: .init(start: 10, end: 50), source: .audio, references: [first.identity, second.identity])
        try store.saveDetection(record, for: first.identity, track: "eng")
        let detection = try #require(FileManager.default.contentsOfDirectory(at: cache, includingPropertiesForKeys: nil).first { $0 != raw })
        try FileManager.default.setAttributes([.modificationDate: old], ofItemAtPath: detection.path)
        #expect(store.detection(for: first.identity, track: "eng") == record)
        #expect(try #require(FileManager.default.attributesOfItem(atPath: detection.path)[.modificationDate] as? Date) > old)
        try FileManager.default.removeItem(atPath: second.identity.path)
        try FileManager.default.setAttributes([.modificationDate: old], ofItemAtPath: detection.path)
        #expect(store.detection(for: first.identity, track: "eng") == nil)
        #expect(try FileManager.default.attributesOfItem(atPath: detection.path)[.modificationDate] as? Date == old)
    }
    @Test func zeroBudgetPersistsNoFingerprintsAndEveryWriteRespectsLimit() throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let store = IntroStore(directory: root.appendingPathComponent("cache"), maximumBytes: 0)
        let observation = try snapshot(root, episode: 1)
        try store.saveFingerprint(observation.words, for: observation.identity, stream: 0)
        try store.saveObservation(observation)
        #expect(store.storage.usageBytes == 0)
        #expect(store.fingerprint(for: observation.identity, stream: 0) == nil)
        let limited = IntroStore(directory: root.appendingPathComponent("bounded"), maximumBytes: 12_000)
        for episode in 1...8 {
            try limited.saveObservation(snapshot(root, episode: episode))
            #expect(limited.storage.usageBytes <= 12_000)
        }
    }
}
