import Foundation

/// What Player knows about a file when it asks TVmaze which series it belongs to.
public struct TVmazeQuery: Sendable, Hashable {
    public let title: String
    public let season: Int?
    public let episode: Int?
    public let folder: URL?

    public init(title: String, season: Int? = nil, episode: Int? = nil, folder: URL? = nil) {
        self.title = title; self.season = season; self.episode = episode; self.folder = folder
    }

    public init?(media url: URL) {
        let entry = PlaybackHistoryEntry(id: UUID(), url: url, lastPlayed: Date(), position: 0, duration: 0)
        let title = entry.cardTitle.show
        guard !title.isEmpty, title != "/" else { return nil }
        let parsed = OpenSubtitlesEpisodeQuery(url.deletingPathExtension().lastPathComponent, fallbackTitle: title)
        self.init(title: title, season: parsed?.season, episode: parsed?.episode, folder: url.deletingLastPathComponent().standardizedFileURL)
    }

    public init?(entry: PlaybackHistoryEntry) { self.init(media: entry.url) }

    /// Spelling, case, accents, and punctuation never separate two series.
    public static func normalize(_ text: String) -> String {
        // Apostrophes join a word rather than separate it: "Marvel’s" is "marvels".
        text.folding(options: [.caseInsensitive, .diacriticInsensitive], locale: Locale(identifier: "en_US_POSIX"))
            .replacingOccurrences(of: "[’'ʼ`]", with: "", options: .regularExpression)
            .split(whereSeparator: { !$0.isLetter && !$0.isNumber }).joined(separator: " ")
    }

    public var key: String { Self.normalize(title) }
    /// Remakes share a title, so a match settled by episode number belongs to one folder.
    var scopedKey: String { key + "@" + (folder?.path ?? "") }
}

/// Series choices that survive relaunches: automatic matches (so cards render
/// without a search) and the user's own corrections.
struct TVmazeMatchStore {
    struct Record: Codable, Equatable {
        var showID: Int?
        var checkedAt: Date
        var aliasesChecked: Bool
    }
    struct Contents: Codable, Equatable {
        var overrides: [String: Int] = [:]
        var matches: [String: Record] = [:]
    }

    private let file: URL?
    private(set) var contents = Contents()
    private static let limit = 500

    init(file: URL?) {
        self.file = file
        if let file, let data = try? Data(contentsOf: file), let decoded = try? JSONDecoder().decode(Contents.self, from: data) {
            contents = decoded
        }
    }

    mutating func setOverride(_ id: Int?, for key: String) {
        contents.overrides[key] = id
        save()
    }

    mutating func setMatch(_ record: Record?, for key: String) {
        contents.matches[key] = record
        if contents.matches.count > Self.limit {
            for (stale, _) in contents.matches.sorted(by: { $0.value.checkedAt < $1.value.checkedAt }).prefix(contents.matches.count - Self.limit) {
                contents.matches[stale] = nil
            }
        }
        save()
    }

    mutating func removeMatches() { contents.matches = [:]; save() }
    mutating func removeAll() { contents = Contents(); save() }

    private func save() {
        guard let file else { return }
        try? FileManager.default.createDirectory(at: file.deletingLastPathComponent(), withIntermediateDirectories: true)
        try? JSONEncoder().encode(contents).write(to: file, options: .atomic)
    }
}

public actor TVmazeService {
    /// Replaceable so UI tests can run without the network.
    nonisolated(unsafe) public static var shared = TVmazeService()

    private let http: TVmazeHTTP
    private var store: TVmazeMatchStore
    private let now: @Sendable () -> Date
    private var resolving: [String: Task<TVmazeShow?, Error>] = [:]

    private static let day: TimeInterval = 86_400

    public static func defaultMatchFile() -> URL {
        FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("Player/TVmaze/Matches.json")
    }

    public init(http: TVmazeHTTP = TVmazeHTTP(), matchFile: URL? = TVmazeService.defaultMatchFile(),
                now: @escaping @Sendable () -> Date = { Date() }) {
        self.http = http; self.now = now
        store = TVmazeMatchStore(file: matchFile)
    }

    // MARK: Matching

    public func hasOverride(for query: TVmazeQuery) -> Bool { store.contents.overrides[query.key] != nil }

    /// Pin a series, or pass nil to return to automatic matching.
    public func setOverride(_ show: TVmazeShow?, for query: TVmazeQuery) {
        store.setOverride(show?.id, for: query.key)
    }

    public func show(for query: TVmazeQuery, matchAliases: Bool = false) async throws -> TVmazeShow? {
        let key = query.key
        guard !key.isEmpty else { return nil }
        if let id = store.contents.overrides[key], let show = try await details(id) { return show }
        for candidate in [key, query.scopedKey] {
            guard let record = store.contents.matches[candidate] else { continue }
            if let id = record.showID {
                if let show = try await details(id) { return show }
                store.setMatch(nil, for: candidate)
            } else if now().timeIntervalSince(record.checkedAt) < Self.day, record.aliasesChecked || !matchAliases {
                return nil
            }
        }
        let flight = query.scopedKey + (matchAliases ? "+aliases" : "")
        if let running = resolving[flight] { return try await running.value }
        let task = Task { try await self.search(query, matchAliases: matchAliases) }
        resolving[flight] = task
        defer { resolving[flight] = nil }
        return try await task.value
    }

    private struct SearchMatch: Decodable { let show: TVmazeShow }
    private struct Alias: Decodable { let name: String }

    private func search(_ query: TVmazeQuery, matchAliases: Bool) async throws -> TVmazeShow? {
        let results = try await searchResults(query.title)
        var matches = results.filter { TVmazeQuery.normalize($0.name) == query.key }
        if matches.isEmpty, matchAliases {
            for show in results.prefix(3) {
                let names = try await aliases(of: show)
                if names.contains(where: { TVmazeQuery.normalize($0) == query.key }) { matches.append(show) }
            }
        }
        let show: TVmazeShow?
        var recordKey = query.key
        if matches.count > 1 {
            recordKey = query.scopedKey
            guard let season = query.season, let episode = query.episode else { return nil }
            show = try await distinguishRemakes(matches, season: season, episode: episode)
        } else {
            show = matches.first
        }
        // An ambiguous remake is not cached: a later file may settle it.
        if matches.count > 1 && show == nil { return nil }
        store.setMatch(.init(showID: show?.id, checkedAt: now(), aliasesChecked: matchAliases), for: recordKey)
        return show
    }

    private func searchResults(_ title: String) async throws -> [TVmazeShow] {
        var search = URLComponents(string: "https://api.tvmaze.com/search/shows")!
        search.queryItems = [URLQueryItem(name: "q", value: title)]
        guard let url = search.url, let data = try await http.get(url, freshFor: Self.day) else { return [] }
        return try JSONDecoder().decode([SearchMatch].self, from: data).map(\.show)
    }

    private func aliases(of show: TVmazeShow) async throws -> [String] {
        guard let data = try await http.get(URL(string: "https://api.tvmaze.com/shows/\(show.id)/akas")!, freshFor: 7 * Self.day) else { return [] }
        return try JSONDecoder().decode([Alias].self, from: data).map(\.name)
    }

    private func distinguishRemakes(_ candidates: [TVmazeShow], season: Int, episode: Int) async throws -> TVmazeShow? {
        var match: TVmazeShow?
        for show in candidates {
            let url = URL(string: "https://api.tvmaze.com/shows/\(show.id)/episodebynumber?season=\(season)&number=\(episode)")!
            guard try await http.get(url, freshFor: 7 * Self.day) != nil else { continue }
            guard match == nil else { return nil }
            match = show
        }
        return match
    }

    private func details(_ id: Int) async throws -> TVmazeShow? {
        guard let data = try await http.get(URL(string: "https://api.tvmaze.com/shows/\(id)")!, freshFor: 3 * Self.day) else { return nil }
        return try JSONDecoder().decode(TVmazeShow.self, from: data)
    }

    /// Every close match for a title, for the "wrong show?" picker.
    public func candidates(matching title: String) async throws -> [TVmazeShow] {
        let trimmed = title.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return [] }
        return try await searchResults(trimmed)
    }

    // MARK: Series data

    public func episodes(of show: TVmazeShow) async throws -> EpisodeCatalog {
        let url = URL(string: "https://api.tvmaze.com/shows/\(show.id)/episodes?specials=1")!
        // A finished series rarely changes; a running one gains episodes.
        let fresh = show.status == "Ended" ? 30 * Self.day : Self.day / 2
        guard let data = try await http.get(url, freshFor: fresh) else { return EpisodeCatalog([]) }
        return EpisodeCatalog(try JSONDecoder().decode([TVmazeEpisode].self, from: data))
    }

    public func cast(of show: TVmazeShow) async throws -> [TVmazeCastMember] {
        guard let data = try await http.get(URL(string: "https://api.tvmaze.com/shows/\(show.id)/cast")!, freshFor: 14 * Self.day) else { return [] }
        return try JSONDecoder().decode([TVmazeCastMember].self, from: data)
    }

    /// The series and its episode list for a file, or nil when TVmaze has no confident match.
    public func catalog(for query: TVmazeQuery, options: TVmazeOptions = TVmazeOptions()) async throws -> (show: TVmazeShow, catalog: EpisodeCatalog)? {
        guard let show = try await show(for: query, matchAliases: options.matchAliases) else { return nil }
        return (show, try await episodes(of: show))
    }

    // MARK: Images

    private static func isTVmazeImage(_ url: URL) -> Bool { url.scheme == "https" && url.host == "static.tvmaze.com" }

    public func image(_ link: String?) async throws -> Data? {
        guard let link, let url = URL(string: link), Self.isTVmazeImage(url) else { return nil }
        return try await http.get(url, freshFor: 30 * Self.day)
    }

    public func poster(of show: TVmazeShow, options: TVmazeOptions = TVmazeOptions()) async throws -> Data? {
        if options.highResolutionPosters, let original = try? await image(show.image?.original) { return original }
        return try await image(show.image?.medium)
    }

    public func poster(for entry: PlaybackHistoryEntry, options: TVmazeOptions = TVmazeOptions()) async throws -> Data? {
        guard let query = TVmazeQuery(entry: entry), let show = try await show(for: query, matchAliases: options.matchAliases) else { return nil }
        return try await poster(of: show, options: options)
    }

    /// The still for the episode a history entry points at.
    public func episodeStill(for entry: PlaybackHistoryEntry, options: TVmazeOptions = TVmazeOptions()) async throws -> Data? {
        guard let query = TVmazeQuery(entry: entry), let season = query.season, let number = query.episode,
              let found = try await catalog(for: query, options: options),
              let episode = found.catalog.episode(EpisodeRef(season: season, number: number)) else { return nil }
        return try await image(episode.image?.original ?? episode.image?.medium)
    }

    // MARK: Subtitles

    public func subtitleHints(for media: URL, options: TVmazeOptions = TVmazeOptions()) async throws -> SubtitleShowHints? {
        guard let query = TVmazeQuery(media: media), let show = try await show(for: query, matchAliases: options.matchAliases) else { return nil }
        let alternates = options.matchAliases ? try await aliases(of: show) : []
        return SubtitleShowHints(name: show.name, imdbID: show.imdbNumericID, sourceTitle: query.title, alternateTitles: alternates)
    }

    // MARK: Maintenance

    public func cacheSize() async -> Int { await http.usageBytes() }

    /// Forget downloaded data and automatic matches. Manual corrections stay.
    public func clearCache() async {
        await http.removeAll()
        store.removeMatches()
    }

    /// Also forget manual corrections.
    public func resetMatches() async {
        await http.removeAll()
        store.removeAll()
    }
}
