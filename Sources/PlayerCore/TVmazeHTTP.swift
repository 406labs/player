import Foundation
#if canImport(FoundationNetworking)
import FoundationNetworking
#endif
#if canImport(CryptoKit)
import CryptoKit
#else
import Crypto
#endif

/// Every TVmaze request goes through here: paced under the API's rate limit,
/// revalidated with ETags, shared between concurrent callers, and cached on disk
/// so cards still render offline.
public actor TVmazeHTTP {
    public typealias Fetch = @Sendable (URLRequest) async throws -> (Data, URLResponse)

    private struct Meta: Codable { var url: String; var etag: String?; var fetchedAt: Date }
    private struct Entry { var meta: Meta; var body: Data }

    public static let apiHost = "api.tvmaze.com"
    private static let maximumCacheBytes = 96 << 20

    private let fetch: Fetch
    private let directory: URL?
    private let now: @Sendable () -> Date
    private let sleep: @Sendable (TimeInterval) async throws -> Void
    private let limit: Int
    private let window: TimeInterval
    private var reserved: [Date] = []
    private var blockedUntil = Date.distantPast
    private var inflight: [String: Task<Data?, Error>] = [:]
    private var memory: [String: Entry] = [:]
    private var writes = 0

    public static func defaultDirectory() -> URL {
        FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask)[0].appendingPathComponent("Player/TVmaze", isDirectory: true)
    }

    /// TVmaze permits at least 20 calls every 10 seconds per address; stay just under.
    public init(directory: URL? = TVmazeHTTP.defaultDirectory(), requestsPerWindow: Int = 18, window: TimeInterval = 10,
                now: @escaping @Sendable () -> Date = { Date() },
                sleep: @escaping @Sendable (TimeInterval) async throws -> Void = { try await Task.sleep(for: .seconds($0)) },
                fetch: Fetch? = nil) {
        self.directory = directory; self.limit = max(1, requestsPerWindow); self.window = window
        self.now = now; self.sleep = sleep
        if let fetch { self.fetch = fetch } else {
            let configuration = URLSessionConfiguration.ephemeral
            configuration.urlCache = nil
            configuration.requestCachePolicy = .reloadIgnoringLocalCacheData
            configuration.timeoutIntervalForRequest = 12
            configuration.httpMaximumConnectionsPerHost = 4
            configuration.httpShouldSetCookies = false
            let session = URLSession(configuration: configuration)
            self.fetch = { try await session.data(for: $0) }
        }
    }

    /// Returns nil when TVmaze reports 404. A stale cached copy answers when the
    /// network is unreachable or the service is unhealthy.
    public func get(_ url: URL, freshFor: TimeInterval) async throws -> Data? {
        try Task.checkCancellation()
        let key = Self.key(url)
        let cached = load(key)
        if let cached, now().timeIntervalSince(cached.meta.fetchedAt) < freshFor { return cached.body }
        if let running = inflight[key] { return try await running.value }
        let task = Task { try await self.revalidate(url, key: key, cached: cached) }
        inflight[key] = task
        defer { inflight[key] = nil }
        return try await task.value
    }

    public func removeAll() {
        memory = [:]
        if let directory { try? FileManager.default.removeItem(at: directory) }
    }

    public func usageBytes() -> Int { Self.files(in: directory).reduce(0) { $0 + $1.size } }

    private func revalidate(_ url: URL, key: String, cached: Entry?) async throws -> Data? {
        var attempts = 0
        while true {
            attempts += 1
            if url.host == Self.apiHost { try await pace() }
            var request = URLRequest(url: url)
            request.setValue("Player/0.1 (macOS)", forHTTPHeaderField: "User-Agent")
            if let etag = cached?.meta.etag { request.setValue(etag, forHTTPHeaderField: "If-None-Match") }
            let data: Data, response: URLResponse
            do { (data, response) = try await fetch(request) }
            catch is CancellationError { throw CancellationError() }
            catch let error as URLError where error.code == .cancelled { throw error }
            catch {
                if let cached { return cached.body }
                throw error
            }
            guard let http = response as? HTTPURLResponse else {
                if let cached { return cached.body }
                throw URLError(.badServerResponse)
            }
            switch http.statusCode {
            case 200:
                store(Entry(meta: Meta(url: url.absoluteString, etag: http.value(forHTTPHeaderField: "ETag"), fetchedAt: now()), body: data), key: key)
                return data
            case 304:
                guard var cached else { throw URLError(.badServerResponse) }
                cached.meta.fetchedAt = now()
                store(cached, key: key)
                return cached.body
            case 404:
                remove(key)
                return nil
            case 429:
                let wait = Self.retryAfter(http)
                blockedUntil = max(blockedUntil, now().addingTimeInterval(wait))
                if attempts < 3 { continue }
                if let cached { return cached.body }
                throw URLError(.resourceUnavailable)
            default:
                if let cached { return cached.body }
                throw URLError(.badServerResponse)
            }
        }
    }

    /// Reserve a send time before sleeping so concurrent callers queue behind each other.
    private func pace() async throws {
        let current = now()
        reserved.removeAll { $0 <= current.addingTimeInterval(-window) }
        var slot = max(current, blockedUntil)
        if reserved.count >= limit { slot = max(slot, reserved[reserved.count - limit].addingTimeInterval(window)) }
        reserved.append(slot)
        let wait = slot.timeIntervalSince(current)
        if wait > 0 { try await sleep(wait) }
    }

    private static func retryAfter(_ response: HTTPURLResponse) -> TimeInterval {
        guard let value = response.value(forHTTPHeaderField: "Retry-After"), let seconds = Double(value) else { return 2 }
        return min(30, max(1, seconds))
    }

    private static func key(_ url: URL) -> String {
        SHA256.hash(data: Data(url.absoluteString.utf8)).map { String(format: "%02x", $0) }.joined()
    }

    // MARK: Storage

    private func load(_ key: String) -> Entry? {
        guard let directory else { return memory[key] }
        guard let meta = try? JSONDecoder().decode(Meta.self, from: Data(contentsOf: directory.appendingPathComponent(key + ".meta"))),
              let body = try? Data(contentsOf: directory.appendingPathComponent(key + ".body")) else { return nil }
        return Entry(meta: meta, body: body)
    }

    private func store(_ entry: Entry, key: String) {
        guard let directory else { memory[key] = entry; return }
        do {
            try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
            try entry.body.write(to: directory.appendingPathComponent(key + ".body"), options: .atomic)
            try JSONEncoder().encode(entry.meta).write(to: directory.appendingPathComponent(key + ".meta"), options: .atomic)
        } catch { return }
        writes += 1
        if writes % 20 == 0 { prune() }
    }

    private func remove(_ key: String) {
        guard let directory else { memory[key] = nil; return }
        try? FileManager.default.removeItem(at: directory.appendingPathComponent(key + ".meta"))
        try? FileManager.default.removeItem(at: directory.appendingPathComponent(key + ".body"))
    }

    private func prune() {
        var files = Self.files(in: directory).sorted { $0.date < $1.date }
        var total = files.reduce(0) { $0 + $1.size }
        while total > Self.maximumCacheBytes, let oldest = files.first {
            try? FileManager.default.removeItem(at: oldest.url)
            total -= oldest.size
            files.removeFirst()
        }
    }

    private static func files(in directory: URL?) -> [(url: URL, size: Int, date: Date)] {
        guard let directory, let urls = try? FileManager.default.contentsOfDirectory(
            at: directory, includingPropertiesForKeys: [.fileSizeKey, .contentModificationDateKey]) else { return [] }
        return urls.compactMap { url in
            let values = try? url.resourceValues(forKeys: [.fileSizeKey, .contentModificationDateKey])
            return (url, values?.fileSize ?? 0, values?.contentModificationDate ?? .distantPast)
        }
    }
}
