import Foundation

/// One budget covers retained observations and expendable analysis results.
/// Explicit user overrides are never evicted or cleared with the cache.
public final class IntroCacheStorage {
    private static let lock = NSRecursiveLock()
    private static let budgetLock = NSLock()
    private static var budget = 100_000_000
    public static var maximumBytes: Int {
        get { budgetLock.lock(); defer { budgetLock.unlock() }; return budget }
        set { budgetLock.lock(); defer { budgetLock.unlock() }; budget = max(0, newValue) }
    }
    public static let defaultDirectory = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("Player/Intros", isDirectory: true)
    public let directory: URL
    private let fixedBudget: Int?
    public init(directory: URL = IntroCacheStorage.defaultDirectory, maximumBytes: Int? = nil) {
        self.directory = directory; fixedBudget = maximumBytes.map { max(0, $0) }
    }
    static func synchronized<T>(_ work: () throws -> T) rethrows -> T {
        lock.lock(); defer { lock.unlock() }; return try work()
    }
    func write(_ data: Data, to file: URL, lastUsed: Date? = nil) throws {
        try Self.synchronized {
            try FileManager.default.createDirectory(at: file.deletingLastPathComponent(), withIntermediateDirectories: true)
            try data.write(to: file, options: .atomic)
            if let lastUsed { try FileManager.default.setAttributes([.modificationDate: lastUsed], ofItemAtPath: file.path) }
            enforceLimit()
        }
    }
    /// Cache files use modification time as a persistent last-use timestamp.
    /// Call only after a usable cache hit, never during maintenance scans.
    func touch(_ file: URL) {
        Self.synchronized {
            try? FileManager.default.setAttributes([.modificationDate: Date()], ofItemAtPath: file.path)
        }
    }
    private struct Entry {
        let file: URL
        let bytes: Int
        let date: Date
    }
    private func entries() -> [Entry] {
        let keys: [URLResourceKey] = [.isRegularFileKey, .fileSizeKey, .contentModificationDateKey]
        guard let files = FileManager.default.enumerator(at: directory, includingPropertiesForKeys: keys,
                                                        options: [.skipsHiddenFiles]) else { return [] }
        return files.compactMap { item in
            guard let file = item as? URL, ["json", "plist"].contains(file.pathExtension),
                  let values = try? file.resourceValues(forKeys: Set(keys)), values.isRegularFile == true,
                  let bytes = values.fileSize else { return nil }
            let library = file.path.contains("/Library-v1/")
            // Legacy cache names are hashes, so inspect the record to protect dismissals.
            if !library, bytes <= 1_048_576, let data = try? Data(contentsOf: file),
               let record = try? JSONDecoder().decode(IntroRecord.self, from: data), record.source != .audio { return nil }
            return Entry(file: file, bytes: bytes, date: values.contentModificationDate ?? .distantPast)
        }
    }
    public var usageBytes: Int { Self.synchronized { entries().reduce(0) { $0 + $1.bytes } } }
    public func enforceLimit() {
        Self.synchronized {
            let files = entries()
            var total = files.reduce(0) { $0 + $1.bytes }
            let limit = fixedBudget ?? Self.maximumBytes
            guard total > limit else { return }
            for entry in files.sorted(by: { $0.date == $1.date ? $0.file.path < $1.file.path : $0.date < $1.date }) {
                guard total > limit else { break }
                if (try? FileManager.default.removeItem(at: entry.file)) != nil { total -= entry.bytes }
            }
        }
    }
    public func clear() {
        Self.synchronized { for entry in entries() { try? FileManager.default.removeItem(at: entry.file) } }
    }
}
