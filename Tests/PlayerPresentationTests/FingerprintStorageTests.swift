import Foundation
import Testing
import PlayerCore
@testable import PlayerPresentation

/// Every test passes its own byte budget, so none of them touches the process-wide fingerprint budget.
final class FingerprintStorageTests {
    private let root = FileManager.default.temporaryDirectory
        .appendingPathComponent("player-fingerprints-\(UUID().uuidString)", isDirectory: true)
    private var cache: URL { root.appendingPathComponent("Intros", isDirectory: true) }
    private let scheduler = ManualScheduler()
    private let queue = DispatchQueue(label: "fingerprint-storage-tests")

    init() throws { try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true) }

    deinit { try? FileManager.default.removeItem(at: root) }

    private func media(_ number: Int) throws -> IntroMediaIdentity {
        let file = root.appendingPathComponent("Show S01E\(number).mkv")
        try Data([UInt8(number)]).write(to: file)
        return try #require(IntroMediaIdentity(url: file))
    }

    private func words(_ seed: UInt32) -> [UInt32] { (0..<600).map { UInt32($0) &* 2654435761 &+ seed } }

    private func storeFiles() -> [URL] {
        (FileManager.default.enumerator(at: cache, includingPropertiesForKeys: nil)?.compactMap { $0 as? URL } ?? [])
            .filter { $0.pathExtension == "json" }
    }

    /// Lets the background work finish, then delivers its result on the main scheduler.
    private func settle() {
        queue.sync {}
        scheduler.advance(by: 0)
    }

    @Test func measuresUsageOnTheSchedulerAfterBackgroundWork() throws {
        let store = IntroStore(directory: cache, maximumBytes: .max)
        try store.saveFingerprint(words(1), for: try media(1), stream: 0)
        let storage = FingerprintStorage(directory: cache, scheduler: scheduler, queue: queue)
        storage.refresh()
        #expect(storage.updating)
        queue.sync {}
        #expect(storage.usageBytes == 0, "Usage is published on the main scheduler, not the background queue")
        scheduler.advance(by: 0)
        #expect(storage.usageBytes == store.storage.usageBytes)
        #expect(storage.usageBytes > 0)
        #expect(!storage.updating)
    }

    @Test func clearingKeepsDismissedSegments() throws {
        let store = IntroStore(directory: cache, maximumBytes: .max)
        let dismissed = try media(1), cached = try media(2)
        try store.saveOverride(.init(interval: nil, source: .dismissed), for: dismissed)
        try store.saveFingerprint(words(2), for: cached, stream: 0)
        try store.saveDetection(.init(interval: IntroInterval(start: 10, end: 90), source: .audio), for: cached, track: "eng")
        let storage = FingerprintStorage(directory: cache, scheduler: scheduler, queue: queue)
        storage.clear()
        settle()
        #expect(storage.usageBytes == 0)
        #expect(store.fingerprint(for: cached, stream: 0) == nil)
        #expect(store.detection(for: cached, track: "eng") == nil)
        #expect(store.override(for: dismissed)?.source == .dismissed)
    }

    @Test func lowerLimitRemovesTheLeastRecentlyUsedFingerprintFirst() throws {
        let store = IntroStore(directory: cache, maximumBytes: .max)
        let older = try media(1), newer = try media(2)
        try store.saveFingerprint(words(1), for: older, stream: 0)
        for file in storeFiles() {
            try FileManager.default.setAttributes([.modificationDate: Date(timeIntervalSince1970: 100)], ofItemAtPath: file.path)
        }
        try store.saveFingerprint(words(2), for: newer, stream: 0)
        let total = store.storage.usageBytes
        let budget = total - 1
        let storage = FingerprintStorage(directory: cache, scheduler: scheduler, queue: queue)
        storage.trim(toBytes: budget)
        settle()
        #expect(storage.usageBytes <= budget)
        #expect(storage.usageBytes > 0)
        #expect(store.fingerprint(for: older, stream: 0) == nil)
        #expect(store.fingerprint(for: newer, stream: 0) == words(2))
    }

    @Test func zeroLimitKeepsNoFingerprints() throws {
        let store = IntroStore(directory: cache, maximumBytes: .max)
        let dismissed = try media(3)
        try store.saveFingerprint(words(1), for: try media(1), stream: 0)
        try store.saveFingerprint(words(2), for: try media(2), stream: 0)
        try store.saveOverride(.init(interval: nil, source: .dismissed), for: dismissed)
        let storage = FingerprintStorage(directory: cache, scheduler: scheduler, queue: queue)
        storage.trim(toBytes: 0)
        settle()
        #expect(storage.usageBytes == 0)
        #expect(store.storage.usageBytes == 0)
        #expect(store.override(for: dismissed)?.source == .dismissed)
    }
}
