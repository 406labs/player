import Foundation
#if canImport(FoundationNetworking)
import FoundationNetworking
#endif
import Testing
@testable import PlayerCore

/// Serves canned TVmaze responses and records every request.
private final class FakeTVmaze: @unchecked Sendable {
    struct Reply { var status = 200; var body = ""; var etag: String?; var headers: [String: String] = [:] }
    private let lock = NSLock()
    private var replies: [String: [Reply]]
    private(set) var requests: [URLRequest] = []

    init(_ replies: [String: Reply]) { self.replies = replies.mapValues { [$0] } }

    func queue(_ url: String, _ reply: [Reply]) { lock.withLock { replies[url] = reply } }
    func count(_ url: String) -> Int { lock.withLock { requests.filter { $0.url?.absoluteString == url }.count } }
    var total: Int { lock.withLock { requests.count } }

    func fetch(_ request: URLRequest) throws -> (Data, URLResponse) {
        guard let url = request.url else { throw URLError(.badURL) }
        let found: Reply? = lock.withLock {
            requests.append(request)
            guard var queue = replies[url.absoluteString] else { return nil }
            let next = queue.count > 1 ? queue.removeFirst() : queue[0]
            replies[url.absoluteString] = queue
            return next
        }
        guard let reply = found else {
            Issue.record("Unexpected request: \(url)")
            throw URLError(.fileDoesNotExist)
        }
        var headers = reply.headers
        if let etag = reply.etag { headers["ETag"] = etag }
        return (Data(reply.body.utf8), HTTPURLResponse(url: url, statusCode: reply.status, httpVersion: nil, headerFields: headers)!)
    }
}

private final class Clock: @unchecked Sendable {
    private let lock = NSLock()
    private var current = Date(timeIntervalSince1970: 1_700_000_000)
    private(set) var slept: [TimeInterval] = []
    var now: Date { lock.withLock { current } }
    func advance(_ seconds: TimeInterval) { lock.withLock { current = current.addingTimeInterval(seconds) } }
    func sleep(_ seconds: TimeInterval) { lock.withLock { slept.append(seconds); current = current.addingTimeInterval(seconds) } }
    var totalSlept: TimeInterval { lock.withLock { slept.reduce(0, +) } }
}

struct TVmazeHTTPTests {
    private let url = URL(string: "https://api.tvmaze.com/shows/1")!

    private func http(_ fake: FakeTVmaze, clock: Clock = Clock(), limit: Int = 18) -> TVmazeHTTP {
        TVmazeHTTP(directory: nil, requestsPerWindow: limit, now: { clock.now }, sleep: { clock.sleep($0) }, fetch: { try fake.fetch($0) })
    }

    @Test func freshCopiesSkipTheNetworkAndStaleCopiesRevalidateWithETag() async throws {
        let fake = FakeTVmaze([url.absoluteString: .init(body: "one", etag: "\"v1\"")])
        let clock = Clock()
        let client = http(fake, clock: clock)
        #expect(try await client.get(url, freshFor: 60) == Data("one".utf8))
        clock.advance(30)
        #expect(try await client.get(url, freshFor: 60) == Data("one".utf8))
        #expect(fake.total == 1)
        clock.advance(60)
        fake.queue(url.absoluteString, [.init(status: 304)])
        #expect(try await client.get(url, freshFor: 60) == Data("one".utf8))
        #expect(fake.requests.last?.value(forHTTPHeaderField: "If-None-Match") == "\"v1\"")
        // The 304 restarts freshness.
        _ = try await client.get(url, freshFor: 60)
        #expect(fake.total == 2)
    }

    @Test func changedContentReplacesTheCopy() async throws {
        let fake = FakeTVmaze([url.absoluteString: .init(body: "old", etag: "\"a\"")])
        let clock = Clock()
        let client = http(fake, clock: clock)
        _ = try await client.get(url, freshFor: 1)
        clock.advance(5)
        fake.queue(url.absoluteString, [.init(body: "new", etag: "\"b\"")])
        #expect(try await client.get(url, freshFor: 1) == Data("new".utf8))
    }

    @Test func notFoundIsNilAndForgotten() async throws {
        let fake = FakeTVmaze([url.absoluteString: .init(status: 404)])
        #expect(try await http(fake).get(url, freshFor: 60) == nil)
    }

    @Test func staleCopyAnswersWhenOfflineOrUnhealthy() async throws {
        let fake = FakeTVmaze([url.absoluteString: .init(body: "kept")])
        let clock = Clock()
        let client = http(fake, clock: clock)
        _ = try await client.get(url, freshFor: 1)
        clock.advance(10)
        fake.queue(url.absoluteString, [.init(status: 503)])
        #expect(try await client.get(url, freshFor: 1) == Data("kept".utf8))
        let offline = TVmazeHTTP(directory: nil, now: { clock.now }, sleep: { clock.sleep($0) }, fetch: { _ in throw URLError(.notConnectedToInternet) })
        await #expect(throws: URLError.self) { try await offline.get(url, freshFor: 1) }
    }

    @Test func tooManyRequestsWaitForRetryAfterThenSucceed() async throws {
        let fake = FakeTVmaze([url.absoluteString: .init(status: 429, headers: ["Retry-After": "4"])])
        fake.queue(url.absoluteString, [.init(status: 429, headers: ["Retry-After": "4"]), .init(body: "ok")])
        let clock = Clock()
        #expect(try await http(fake, clock: clock).get(url, freshFor: 60) == Data("ok".utf8))
        #expect(clock.totalSlept >= 4)
        #expect(fake.total == 2)
    }

    @Test func persistentRateLimitingFails() async throws {
        let fake = FakeTVmaze([url.absoluteString: .init(status: 429)])
        await #expect(throws: URLError.self) { try await http(fake).get(url, freshFor: 60) }
        #expect(fake.total == 3)
    }

    @Test func requestsStayUnderTheWindowLimit() async throws {
        var replies: [String: FakeTVmaze.Reply] = [:]
        for id in 1...7 { replies["https://api.tvmaze.com/shows/\(id)"] = .init(body: "\(id)") }
        let fake = FakeTVmaze(replies)
        let clock = Clock()
        let client = http(fake, clock: clock, limit: 3)
        for id in 1...7 { _ = try await client.get(URL(string: "https://api.tvmaze.com/shows/\(id)")!, freshFor: 60) }
        // Seven calls at three per ten seconds need two full windows to pass.
        #expect(clock.totalSlept >= 20)
    }

    @Test func imagesAreNotPaced() async throws {
        let image = URL(string: "https://static.tvmaze.com/a.jpg")!
        let fake = FakeTVmaze([image.absoluteString: .init(body: "img")])
        let clock = Clock()
        let client = http(fake, clock: clock, limit: 1)
        for _ in 0..<3 { clock.advance(100); _ = try await client.get(image, freshFor: 1) }
        #expect(clock.slept.isEmpty)
    }

    @Test func concurrentCallersShareOneRequest() async throws {
        let fake = FakeTVmaze([url.absoluteString: .init(body: "shared")])
        let client = http(fake)
        let results = try await withThrowingTaskGroup(of: Data?.self) { group in
            for _ in 0..<5 { group.addTask { try await client.get(self.url, freshFor: 60) } }
            return try await group.reduce(into: []) { $0.append($1) }
        }
        #expect(results.allSatisfy { $0 == Data("shared".utf8) })
        #expect(fake.total == 1)
    }

    @Test func diskCacheSurvivesANewClientAndClears() async throws {
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent("tvmaze-http-\(UUID().uuidString)")
        defer { try? FileManager.default.removeItem(at: folder) }
        let fake = FakeTVmaze([url.absoluteString: .init(body: "disk", etag: "\"d\"")])
        let first = TVmazeHTTP(directory: folder, fetch: { try fake.fetch($0) })
        _ = try await first.get(url, freshFor: 60)
        let second = TVmazeHTTP(directory: folder, fetch: { try fake.fetch($0) })
        #expect(try await second.get(url, freshFor: 60) == Data("disk".utf8))
        #expect(fake.total == 1)
        #expect(await second.usageBytes() > 0)
        await second.removeAll()
        #expect(await second.usageBytes() == 0)
    }
}

struct TVmazeServiceTests {
    private static let search = "https://api.tvmaze.com/search/shows?q=Suits"
    private static let first = "https://api.tvmaze.com/shows/1/episodebynumber?season=7&number=13"
    private static let second = "https://api.tvmaze.com/shows/2/episodebynumber?season=7&number=13"
    private static let poster = "https://static.tvmaze.com/poster.jpg"
    private static let unique = #"[{"score":1,"show":{"id":1,"name":"Suits","image":{"medium":"https://static.tvmaze.com/poster.jpg","original":"https://static.tvmaze.com/original.jpg"}}}]"#
    private static let remakes = #"[{"show":{"id":1,"name":"Suits","image":{"medium":"https://static.tvmaze.com/remake.jpg"}}},{"show":{"id":2,"name":"SUITS","image":{"medium":"https://static.tvmaze.com/poster.jpg"}}},{"show":{"id":3,"name":"Suits LA"}}]"#
    private static let still = #"{"image":{"medium":"https://static.tvmaze.com/episode.jpg"}}"#
    private static let showOne = #"{"id":1,"name":"Suits","image":{"medium":"https://static.tvmaze.com/poster.jpg","original":"https://static.tvmaze.com/original.jpg"}}"#
    private static let showTwo = #"{"id":2,"name":"SUITS","image":{"medium":"https://static.tvmaze.com/poster.jpg"}}"#

    private func service(_ responses: [String: FakeTVmaze.Reply], file: URL? = nil, clock: Clock = Clock()) -> (TVmazeService, FakeTVmaze) {
        let fake = FakeTVmaze(responses)
        let http = TVmazeHTTP(directory: nil, now: { clock.now }, sleep: { clock.sleep($0) }, fetch: { try fake.fetch($0) })
        return (TVmazeService(http: http, matchFile: file, now: { clock.now }), fake)
    }

    private func entry(_ filename: String = "Suits.S07E13.mkv") -> PlaybackHistoryEntry {
        PlaybackHistoryEntry(id: UUID(), url: URL(fileURLWithPath: "/private/viewer/Suits/" + filename), lastPlayed: Date(), position: 10, duration: 60)
    }

    private func poster(_ responses: [String: FakeTVmaze.Reply], filename: String = "Suits.S07E13.mkv", options: TVmazeOptions = TVmazeOptions()) async throws -> Data? {
        try await service(responses).0.poster(for: entry(filename), options: options)
    }

    @Test func episodeDistinguishesRemakesAndIgnoresFuzzyResults() async throws {
        let image = try await poster([Self.search: .init(body: Self.remakes), Self.first: .init(status: 404),
                                      Self.second: .init(body: Self.still), "https://api.tvmaze.com/shows/2": .init(body: Self.showTwo),
                                      Self.poster: .init(body: "poster")])
        #expect(image == Data("poster".utf8))
    }

    @Test func ambiguousEpisodesAndUnmatchedTitlesFindNothing() async throws {
        let ambiguous = try await poster([Self.search: .init(body: Self.remakes), Self.first: .init(body: Self.still), Self.second: .init(body: Self.still)])
        let fuzzy = try await poster([Self.search: .init(body: #"[{"show":{"id":3,"name":"Suits LA"}}]"#)])
        #expect(ambiguous == nil)
        #expect(fuzzy == nil)
    }

    @Test func uniqueShowUsesSamePosterWithOrWithoutEpisodeNumber() async throws {
        let responses: [String: FakeTVmaze.Reply] = [Self.search: .init(body: Self.unique), "https://api.tvmaze.com/shows/1": .init(body: Self.showOne),
                                                     Self.poster: .init(body: "poster")]
        #expect(try await poster(responses) == Data("poster".utf8))
        #expect(try await poster(responses, filename: "Pilot.mkv") == Data("poster".utf8))
    }

    @Test func unavailableArtworkAndFailedSearch() async throws {
        let one = ["https://api.tvmaze.com/shows/1": FakeTVmaze.Reply(body: Self.showOne)]
        #expect(try await poster(one.merging([Self.search: .init(body: Self.unique), Self.poster: .init(status: 404)]) { $1 }) == nil)
        #expect(try await poster([Self.search: .init(body: #"[{"show":{"id":1,"name":"Suits","image":null}}]"#),
                                  "https://api.tvmaze.com/shows/1": .init(body: #"{"id":1,"name":"Suits"}"#)]) == nil)
        await #expect(throws: URLError.self) { try await self.poster([Self.search: .init(status: 429)]) }
    }

    @Test func highResolutionPostersPreferTheOriginalAndFallBack() async throws {
        let base: [String: FakeTVmaze.Reply] = [Self.search: .init(body: Self.unique), "https://api.tvmaze.com/shows/1": .init(body: Self.showOne),
                                                Self.poster: .init(body: "medium")]
        let high = TVmazeOptions(highResolutionPosters: true)
        #expect(try await poster(base.merging(["https://static.tvmaze.com/original.jpg": .init(body: "original")]) { $1 }, options: high) == Data("original".utf8))
        #expect(try await poster(base.merging(["https://static.tvmaze.com/original.jpg": .init(status: 404)]) { $1 }, options: high) == Data("medium".utf8))
        #expect(try await poster(base.merging(["https://static.tvmaze.com/original.jpg": .init(body: "original")]) { $1 }) == Data("medium".utf8))
    }

    @Test func imagesMustComeFromTVmazesImageHost() async throws {
        let (service, fake) = service([:])
        #expect(try await service.image("https://evil.example/poster.jpg") == nil)
        #expect(try await service.image("http://static.tvmaze.com/poster.jpg") == nil)
        #expect(fake.total == 0)
    }

    @Test func aMatchIsRememberedSoLaterLookupsSkipTheSearch() async throws {
        let file = FileManager.default.temporaryDirectory.appendingPathComponent("tvmaze-matches-\(UUID().uuidString).json")
        defer { try? FileManager.default.removeItem(at: file) }
        let responses: [String: FakeTVmaze.Reply] = [Self.search: .init(body: Self.unique), "https://api.tvmaze.com/shows/1": .init(body: Self.showOne)]
        let (first, fake) = service(responses, file: file)
        let query = try #require(TVmazeQuery(entry: entry()))
        #expect(try await first.show(for: query)?.id == 1)
        #expect(fake.count(Self.search) == 1)
        // A new process shares the stored match but not the in-memory state.
        let (second, other) = service(responses, file: file)
        #expect(try await second.show(for: query)?.id == 1)
        #expect(other.count(Self.search) == 0)
    }

    @Test func missingShowsAreNotSearchedAgainForADay() async throws {
        let clock = Clock()
        let (service, fake) = service([Self.search: .init(body: "[]")], clock: clock)
        let query = try #require(TVmazeQuery(entry: entry()))
        #expect(try await service.show(for: query) == nil)
        #expect(try await service.show(for: query) == nil)
        #expect(fake.count(Self.search) == 1)
    }

    @Test func manualChoiceWinsAndCanBeUndone() async throws {
        let responses: [String: FakeTVmaze.Reply] = [Self.search: .init(body: Self.unique), "https://api.tvmaze.com/shows/1": .init(body: Self.showOne),
                                                     "https://api.tvmaze.com/shows/2": .init(body: Self.showTwo)]
        let (service, _) = service(responses)
        let query = try #require(TVmazeQuery(entry: entry()))
        #expect(try await service.show(for: query)?.id == 1)
        let other = try JSONDecoder().decode(TVmazeShow.self, from: Data(Self.showTwo.utf8))
        await service.setOverride(other, for: query)
        #expect(await service.hasOverride(for: query))
        #expect(try await service.show(for: query)?.id == 2)
        await service.setOverride(nil, for: query)
        #expect(try await service.show(for: query)?.id == 1)
    }

    @Test func clearingTheCacheKeepsManualChoices() async throws {
        let (service, _) = service(["https://api.tvmaze.com/shows/2": .init(body: Self.showTwo)])
        let query = try #require(TVmazeQuery(entry: entry()))
        await service.setOverride(try JSONDecoder().decode(TVmazeShow.self, from: Data(Self.showTwo.utf8)), for: query)
        await service.clearCache()
        #expect(await service.hasOverride(for: query))
        await service.resetMatches()
        #expect(!(await service.hasOverride(for: query)))
    }

    @Test func alternateTitlesMatchOnlyWhenAsked() async throws {
        let search = "https://api.tvmaze.com/search/shows?q=La%20casa%20de%20papel"
        let money = #"{"id":9,"name":"Money Heist"}"#
        let responses: [String: FakeTVmaze.Reply] = [search: .init(body: "[{\"show\":\(money)}]"),
            "https://api.tvmaze.com/shows/9/akas": .init(body: #"[{"name":"La Casa de Papel","country":{"name":"Spain"}}]"#),
            "https://api.tvmaze.com/shows/9": .init(body: money)]
        let query = TVmazeQuery(title: "La casa de papel", season: 1, episode: 1)
        let (service, _) = service(responses)
        #expect(try await service.show(for: query) == nil)
        #expect(try await service.show(for: query, matchAliases: true)?.name == "Money Heist")
    }

    @Test func punctuationAndAccentsDoNotSeparateSeries() {
        #expect(TVmazeQuery.normalize("Marvel’s Agents of S.H.I.E.L.D.") == TVmazeQuery.normalize("marvels agents of s h i e l d"))
        #expect(TVmazeQuery.normalize("Pokémon") == TVmazeQuery.normalize("pokemon"))
    }

    @Test func showDetailsDecodeLeniently() throws {
        let json = #"""
        {"id":82,"name":"Game of Thrones","url":"https://www.tvmaze.com/shows/82","type":"Scripted","genres":["Drama","Fantasy"],
         "status":"Ended","premiered":"2011-04-17","runtime":null,"averageRuntime":60,"rating":{"average":8.9},
         "network":{"id":8,"name":"HBO"},"webChannel":null,"externals":{"tvrage":24493,"thetvdb":121361,"imdb":"tt0944947"},
         "image":{"medium":"https://static.tvmaze.com/m.jpg"},"summary":"<p>House <b>Stark</b> &amp; friends.</p>"}
        """#
        let show = try JSONDecoder().decode(TVmazeShow.self, from: Data(json.utf8))
        #expect(show.year == 2011 && show.channelName == "HBO" && show.imdbNumericID == 944_947)
        #expect(show.genres == ["Drama", "Fantasy"] && show.plainSummary == "House Stark & friends.")
        let bare = try JSONDecoder().decode(TVmazeShow.self, from: Data(#"{"id":1,"name":"X","genres":null,"rating":"bad"}"#.utf8))
        #expect(bare.genres.isEmpty && bare.rating == nil && bare.imdbNumericID == nil)
    }

    @Test func subtitleHintsCarryTheCorrectedNameAndIdentifiers() async throws {
        let show = #"{"id":1,"name":"Suits","externals":{"imdb":"tt1632701"}}"#
        let (service, _) = service([Self.search: .init(body: "[{\"show\":\(show)}]"), "https://api.tvmaze.com/shows/1": .init(body: show)])
        let hints = try #require(try await service.subtitleHints(for: entry().url))
        #expect(hints == SubtitleShowHints(name: "Suits", imdbID: 1_632_701, sourceTitle: "Suits"))
        #expect(hints.applies(to: "suits"))
        #expect(!hints.applies(to: "Suits LA"))
    }
}

struct EpisodeCatalogTests {
    private static func episode(_ id: Int, _ season: Int, _ number: Int?, _ name: String, type: String = "regular", airdate: String = "2020-01-01") -> String {
        #"{"id":\#(id),"name":"\#(name)","season":\#(season),"number":\#(number.map(String.init) ?? "null"),"type":"\#(type)","airdate":"\#(airdate)"}"#
    }

    private func catalog(_ rows: [String]) throws -> EpisodeCatalog {
        EpisodeCatalog(try JSONDecoder().decode([TVmazeEpisode].self, from: Data("[\(rows.joined(separator: ","))]".utf8)))
    }

    private func files(_ names: [String]) -> [URL] { names.map { URL(fileURLWithPath: "/Shows/Lost/\($0).mkv") } }

    private var lost: [String] {
        [Self.episode(1, 1, 1, "Pilot Part 1"), Self.episode(2, 1, 2, "Pilot Part 2"), Self.episode(3, 1, 3, "Tabula Rasa"),
         Self.episode(4, 1, 4, "Walkabout"), Self.episode(5, 2, 1, "Man of Science, Man of Faith"),
         Self.episode(6, 2, 2, "Adrift", airdate: "2999-01-01"),
         Self.episode(7, 1, nil, "Behind the Scenes", type: "insignificant_special", airdate: "2005-01-01"),
         Self.episode(8, 1, nil, "Recap", type: "significant_special", airdate: "2005-06-01")]
    }

    @Test func multiEpisodeFilenamesClaimEveryEpisode() {
        #expect(EpisodeNumbers.parse("Lost.S01E01E02.720p").map(\.number) == [1, 2])
        #expect(EpisodeNumbers.parse("Lost S01E01-E03").map(\.number) == [1, 2, 3])
        #expect(EpisodeNumbers.parse("Lost S01E01-02").map(\.number) == [1, 2])
        #expect(EpisodeNumbers.parse("Lost S01E01-1080p").map(\.number) == [1])
        #expect(EpisodeNumbers.parse("Lost S01E01 - Pilot").map(\.number) == [1])
        #expect(EpisodeNumbers.parse("Lost 2x05").map(\.number) == [5])
        #expect(EpisodeNumbers.parse("Pilot").isEmpty)
    }

    @Test func nextFollowsEpisodeOrderNotNameOrder() throws {
        let catalog = try catalog(lost)
        // Name order puts the episode-title file before the numbered ones.
        let queue = files(["Lost - Walkabout", "Lost.S01E01.Pilot", "Lost.S01E02", "Lost.S02E01", "Lost.S01E03"])
        let next = catalog.navigate(from: queue[2], in: queue, direction: 1, showTitle: "Lost")
        #expect(next == .file(queue[4]))
        #expect(catalog.navigate(from: queue[4], in: queue, direction: 1, showTitle: "Lost") == .file(queue[0]))
        #expect(catalog.navigate(from: queue[0], in: queue, direction: 1, showTitle: "Lost") == .file(queue[3]))
        #expect(catalog.navigate(from: queue[3], in: queue, direction: 1, showTitle: "Lost") == .none)
        #expect(catalog.navigate(from: queue[1], in: queue, direction: -1, showTitle: "Lost") == .none)
        #expect(catalog.navigate(from: queue[3], in: queue, direction: -1, showTitle: "Lost") == .file(queue[0]))
    }

    @Test func missingEpisodesAndDuplicateFilesAreSkipped() throws {
        let catalog = try catalog(lost)
        let queue = files(["Lost.S01E01", "Lost.S01E01.1080p", "Lost.S01E04"])
        #expect(catalog.navigate(from: queue[0], in: queue, direction: 1, showTitle: "Lost") == .file(queue[2]))
        #expect(catalog.navigate(from: queue[2], in: queue, direction: -1, showTitle: "Lost") == .file(queue[0]))
    }

    @Test func multiEpisodeFileCoversItsWholeRange() throws {
        let catalog = try catalog(lost)
        let queue = files(["Lost.S01E01E02", "Lost.S01E03"])
        #expect(catalog.navigate(from: queue[0], in: queue, direction: 1, showTitle: "Lost") == .file(queue[1]))
        #expect(catalog.missing(in: queue, showTitle: "Lost") == [EpisodeRef(season: 1, number: 4)])
    }

    @Test func unidentifiedFilesFallBackToNameOrder() throws {
        let catalog = try catalog(lost)
        let queue = files(["Extras", "Lost.S01E01", "Trailer"])
        #expect(catalog.navigate(from: queue[0], in: queue, direction: 1, showTitle: "Lost") == .unavailable)
        #expect(catalog.navigate(from: queue[1], in: queue, direction: 1, showTitle: "Lost") == .file(queue[2]))
        #expect(catalog.navigate(from: queue[1], in: queue, direction: -1, showTitle: "Lost") == .file(queue[0]))
    }

    @Test func titlesIdentifyUntaggedFilesOnlyWhenUnambiguous() throws {
        let catalog = try catalog(lost)
        #expect(catalog.refs(for: URL(fileURLWithPath: "/Shows/Lost/Lost - Tabula Rasa.mkv"), showTitle: "Lost") == [EpisodeRef(season: 1, number: 3)])
        // A fragment of a title ("Pilot" of "Pilot Part 1") is not enough.
        #expect(catalog.refs(for: URL(fileURLWithPath: "/Shows/Lost/Lost - Pilot.mkv"), showTitle: "Lost").isEmpty)
        #expect(catalog.refs(for: URL(fileURLWithPath: "/Shows/Lost/Lost - Pilot Part 2.mkv"), showTitle: "Lost") == [EpisodeRef(season: 1, number: 2)])
        #expect(catalog.refs(for: URL(fileURLWithPath: "/Shows/Lost/Lost Walkabout S01E09.mkv"), showTitle: "Lost").isEmpty)
        #expect(catalog.refs(for: URL(fileURLWithPath: "/Shows/Lost/Trailer.mkv"), showTitle: "Lost").isEmpty)
    }

    @Test func missingEpisodesIgnoreOtherSeasonsFutureEpisodesAndSpecials() throws {
        let catalog = try catalog(lost)
        let now = Date(timeIntervalSince1970: 1_700_000_000)
        #expect(catalog.missing(in: files(["Lost.S01E01", "Lost.S01E03"]), showTitle: "Lost", now: now)
            == [EpisodeRef(season: 1, number: 2), EpisodeRef(season: 1, number: 4)])
        // S02E02 has not aired, and season 2 appears only once a file from it exists.
        #expect(catalog.missing(in: files(["Lost.S01E01", "Lost.S01E02", "Lost.S01E03", "Lost.S01E04", "Lost.S02E01"]), showTitle: "Lost", now: now).isEmpty)
        #expect(catalog.missing(in: [], showTitle: "Lost", now: now).isEmpty)
    }

    @Test func seasonProgressCountsFinishedAiredEpisodes() throws {
        let catalog = try catalog(lost)
        let queue = files(["Lost.S01E01", "Lost.S01E02", "Lost.S01E04", "Lost.S02E01"])
        let progress = catalog.seasonProgress(files: queue, finished: [queue[0], queue[1], queue[3]], showTitle: "Lost",
                                              now: Date(timeIntervalSince1970: 1_700_000_000))
        #expect(progress == [SeasonProgress(season: 1, watched: 2, total: 4), SeasonProgress(season: 2, watched: 1, total: 1)])
    }

    @Test func specialsAreNumberedInAirOrder() throws {
        let catalog = try catalog(lost)
        #expect(catalog.episode(EpisodeRef(season: 0, number: 1))?.name == "Behind the Scenes")
        #expect(catalog.episode(EpisodeRef(season: 0, number: 2))?.name == "Recap")
        #expect(catalog.episode(EpisodeRef(season: 0, number: 3)) == nil)
        let queue = files(["Lost.S00E01", "Lost.S00E02"])
        #expect(catalog.navigate(from: queue[0], in: queue, direction: 1, showTitle: "Lost") == .file(queue[1]))
    }

    @Test func episodeDatesParseFromStampsAndDates() throws {
        let rows = try JSONDecoder().decode([TVmazeEpisode].self, from: Data(#"""
        [{"id":1,"name":"A","season":1,"number":1,"airstamp":"2011-06-23T21:00:00-04:00","airdate":"2011-06-23","summary":"<p>Hi&nbsp;there.</p>"},
         {"id":2,"name":"B","season":1,"number":2,"airdate":"2011-06-30"},{"id":3,"name":"C","season":1,"number":3}]
        """#.utf8))
        #expect(rows[0].airDate == Date(timeIntervalSince1970: 1_308_877_200))
        #expect(rows[1].airDate != nil && rows[2].airDate == nil)
        #expect(rows[0].plainSummary == "Hi there.")
    }
}

/// The stub protocol keeps its handler in shared state, so these run one at a time.
@Suite(.serialized) struct OpenSubtitlesHintTests {
    private func client(_ handler: @escaping (URLRequest) throws -> Data) -> OpenSubtitlesClient {
        final class Stub: URLProtocol {
            nonisolated(unsafe) static var handler: ((URLRequest) throws -> Data)?
            override class func canInit(with request: URLRequest) -> Bool { true }
            override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }
            override func startLoading() {
                do {
                    let data = try Self.handler!(request)
                    client?.urlProtocol(self, didReceive: HTTPURLResponse(url: request.url!, statusCode: 200, httpVersion: nil, headerFields: nil)!, cacheStoragePolicy: .notAllowed)
                    client?.urlProtocol(self, didLoad: data)
                } catch { client?.urlProtocol(self, didFailWithError: error) }
                client?.urlProtocolDidFinishLoading(self)
            }
            override func stopLoading() {}
        }
        Stub.handler = handler
        let configuration = URLSessionConfiguration.ephemeral
        configuration.protocolClasses = [Stub.self]
        return OpenSubtitlesClient(apiKey: "key", session: URLSession(configuration: configuration))
    }

    private func queryItems(_ url: URL?) throws -> [URLQueryItem] {
        let url = try #require(url)
        return try #require(URLComponents(url: url, resolvingAgainstBaseURL: false)?.queryItems)
    }

    private func result(parent: String, imdb: Int, season: Int = 2, episode: Int = 3, id: Int) -> String {
        #"{"attributes":{"language":"en","release":"x","feature_details":{"parent_title":"\#(parent)","parent_imdb_id":\#(imdb),"season_number":\#(season),"episode_number":\#(episode)},"files":[{"file_id":\#(id),"file_name":"f\#(id).srt"}]}}"#
    }

    @Test func hintsCorrectTheQueryAndKeepResultsFromTheMatchedSeries() async throws {
        nonisolated(unsafe) var seen: URL?
        let body = "{\"total_pages\":1,\"data\":[\(result(parent: "Money Heist", imdb: 6468322, id: 1)),\(result(parent: "Other Show", imdb: 7, id: 2)),\(result(parent: "Money Heist", imdb: 6468322, season: 1, id: 3))]}"
        let search = client { request in seen = request.url; return Data(body.utf8) }
        let hints = SubtitleShowHints(name: "Money Heist", imdbID: 6_468_322, sourceTitle: "La casa de papel")
        let found = try await search.search(media: URL(fileURLWithPath: "/tmp/x.mkv"), query: "La casa de papel S02E03", language: "en", useHash: false, hints: hints)
        let items = try queryItems(seen)
        #expect(items.first { $0.name == "query" }?.value?.replacingOccurrences(of: "+", with: " ") == "money heist")
        #expect(items.first { $0.name == "parent_imdb_id" }?.value == "6468322")
        #expect(found.items.map(\.id) == [1])
    }

    @Test func hintsForADifferentTitleAreIgnored() async throws {
        nonisolated(unsafe) var seen: URL?
        let search = client { request in seen = request.url; return Data(#"{"data":[]}"#.utf8) }
        let hints = SubtitleShowHints(name: "Money Heist", imdbID: 6_468_322, sourceTitle: "La casa de papel")
        _ = try await search.search(media: URL(fileURLWithPath: "/tmp/x.mkv"), query: "Suits S01E01", language: "en", useHash: false, hints: hints)
        let items = try queryItems(seen)
        #expect(items.first { $0.name == "query" }?.value == "suits")
        #expect(items.first { $0.name == "parent_imdb_id" } == nil)
    }
}
