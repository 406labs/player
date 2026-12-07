import Foundation
#if canImport(FoundationNetworking)
import FoundationNetworking
#endif
import Testing
@testable import PlayerCore

private final class SubtitleStub: URLProtocol, @unchecked Sendable {
    static var handler: ((URLRequest) throws -> (Int, Data))?
    override class func canInit(with request: URLRequest) -> Bool { true }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }
    override func startLoading() {
        do {
            let (status, data) = try Self.handler!(request)
            client?.urlProtocol(self, didReceive: HTTPURLResponse(url: request.url!, statusCode: status, httpVersion: nil, headerFields: nil)!, cacheStoragePolicy: .notAllowed)
            client?.urlProtocol(self, didLoad: data)
            client?.urlProtocolDidFinishLoading(self)
        } catch { client?.urlProtocol(self, didFailWithError: error) }
    }
    override func stopLoading() {}
}

private actor AuthenticationProbe {
    var count = 0
    func rejected() { count += 1 }
}

@Suite(.serialized)
struct OpenSubtitlesTests {
    private func directory() throws -> URL {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        return directory
    }
    private func client(directory: URL? = nil, login: OpenSubtitlesLogin? = nil,
                        onAuthenticationFailure: (@Sendable () async -> Void)? = nil,
                        handler: @escaping (URLRequest) throws -> (Int, Data)) -> OpenSubtitlesClient {
        SubtitleStub.handler = handler
        let configuration = URLSessionConfiguration.ephemeral
        configuration.protocolClasses = [SubtitleStub.self]
        return OpenSubtitlesClient(apiKey: "test-key", login: login, session: URLSession(configuration: configuration), directory: directory,
                                   onAuthenticationFailure: onAuthenticationFailure)
    }
    private let media = URL(fileURLWithPath: "/nonexistent/movie.mkv")
    private let subtitle = OnlineSubtitle(id: 42, name: "movie.srt", release: "movie", language: "en", hashMatch: true, hearingImpaired: false, downloads: 10)
    private let srt = "1\n00:00:01,000 --> 00:00:02,000\nHello\n"

    @Test func hashReadsLittleEndianEdgesAndWrapsOverflow() throws {
        let folder = try directory(); defer { try? FileManager.default.removeItem(at: folder) }
        let url = folder.appendingPathComponent("video")
        var data = Data(repeating: 0, count: 196_608)
        data[0] = 1; data[1] = 1; data[data.count - 65_536] = 2
        data[90_000] = 255 // Middle bytes are deliberately excluded from the fingerprint.
        try data.write(to: url)
        #expect(try OpenSubtitlesHash.compute(url) == "0000000000030103")
        try Data(repeating: 255, count: 131_072).write(to: url)
        #expect(try OpenSubtitlesHash.compute(url) == "000000000001c000")
        try Data(repeating: 0, count: 131_071).write(to: url)
        #expect(try OpenSubtitlesHash.compute(url) == nil)
    }

    @Test func searchDecodesFilesRanksMatchesAndPreservesPagination() async throws {
        let client = client { request in
            #expect(request.value(forHTTPHeaderField: "Api-Key") == "test-key")
            #expect(request.value(forHTTPHeaderField: "User-Agent") == "Player v1.0")
            #expect(request.value(forHTTPHeaderField: "Authorization") == nil)
            let query = URLComponents(url: request.url!, resolvingAgainstBaseURL: false)!.queryItems!
            #expect(query.map(\.name) == ["languages", "page", "query"])
            #expect(query.last?.value == "movie")
            return (200, Data(#"{"total_pages":2,"data":[{"attributes":{"language":"en","release":"Name match","files":[{"file_id":1,"file_name":"one.srt"}]}},{"attributes":{"language":"en","moviehash_match":true,"hearing_impaired":true,"download_count":10,"files":[{"file_id":2,"file_name":"two.srt"},{"file_id":3,"file_name":"part-two.srt"}]}}]}"#.utf8))
        }
        let response = try await client.search(media: media, query: "Movie", language: "EN", useHash: true)
        #expect(response.pages == 2)
        #expect(response.items.count == 3)
        #expect(response.items.first?.hashMatch == true)
        #expect(response.items.first?.hearingImpaired == true)
        #expect(response.items.last?.id == 1)
    }

    @Test func loginHostAndTokenAreUsedForSubsequentRequests() async throws {
        let loginClient = client { request in
            #expect(request.httpMethod == "POST")
            #expect(request.url?.path == "/api/v1/login")
            return (200, Data(#"{"token":"test-token","base_url":"vip-api.opensubtitles.com"}"#.utf8))
        }
        let login = try await loginClient.signIn(username: "user", password: "password")
        let authenticated = client(login: login) { request in
            #expect(request.url?.host == "vip-api.opensubtitles.com")
            #expect(request.value(forHTTPHeaderField: "Authorization") == "Bearer test-token")
            return (200, Data(#"{"data":[]}"#.utf8))
        }
        _ = try await authenticated.search(media: media, query: "movie", language: "en", useHash: false)
    }

    @Test func episodeSearchExcludesOtherShowsAndWrongEpisodesEvenWithHashMatch() async throws {
        let client = client { request in
            let items = URLComponents(url: request.url!, resolvingAgainstBaseURL: false)!.queryItems!
            let parameters = Dictionary(uniqueKeysWithValues: items.map { ($0.name, $0.value!) })
            #expect(parameters["query"] == "suits")
            #expect(parameters["season_number"] == "3")
            #expect(parameters["episode_number"] == "6")
            #expect(parameters["type"] == "episode")
            #expect(parameters["page"] == "2")
            return (200, Data(#"""
            {"total_pages":3,"data":[
              {"attributes":{"language":"es","release":"Suits.S03E06.HDTV.x264-ASAP","feature_details":{"parent_title":"Suits","season_number":3,"episode_number":6},"files":[{"file_id":1,"file_name":"Suits.S03E06.srt"}]}},
              {"attributes":{"language":"es","release":"The Mentalist 3x06 - Pink Chanel Suit","feature_details":{"parent_title":"The Mentalist","season_number":3,"episode_number":6},"files":[{"file_id":2,"file_name":"The Mentalist 3x06 - Pink Chanel Suit.srt"}]}},
              {"attributes":{"language":"es","release":"Suits.S03E06.1080p","files":[{"file_id":3,"file_name":"Suits.S03E06.srt"}]}},
              {"attributes":{"language":"es","release":"The Mentalist 3x06 - Pink Chanel Suit","files":[{"file_id":4,"file_name":"The Mentalist 3x06.srt"}]}},
              {"attributes":{"language":"es","moviehash_match":true,"feature_details":{"parent_title":"Suits","season_number":3,"episode_number":7},"files":[{"file_id":5,"file_name":"Suits.S03E07.srt"}]}},
              {"attributes":{"language":"es","moviehash_match":true,"feature_details":{"parent_title":"The Mentalist","season_number":3,"episode_number":6},"files":[{"file_id":6,"file_name":"Suits.S03E06.srt"}]}},
              {"attributes":{"language":"es","moviehash_match":true,"feature_details":{"parent_title":"Suits","season_number":3,"episode_number":6},"files":[{"file_id":7,"file_name":"translated-name.srt"}]}}
            ]}
            """#.utf8))
        }
        let response = try await client.search(media: media, query: "Suits S03E06", language: "es", useHash: true, page: 2)
        #expect(Set(response.items.map(\.id)) == [1, 3, 7])
        #expect(response.items.first?.id == 7)
        #expect(response.pages == 3)
    }

    @Test func episodeQueryRecognizesReleaseNamesWithoutConfusingMovies() throws {
        for query in ["Suits S03E06", "Suits.S03E06.1080p.WEB-DL", "Suits_3x06", "Suits s3 e6"] {
            let parsed = try #require(OpenSubtitlesEpisodeQuery(query))
            #expect(parsed.title == "Suits")
            #expect(parsed.season == 3)
            #expect(parsed.episode == 6)
        }
        #expect(OpenSubtitlesEpisodeQuery("The Matrix 1999 1080p") == nil)
        #expect(OpenSubtitlesEpisodeQuery("1917") == nil)
        #expect(OpenSubtitlesEpisodeQuery("S01E02") == nil)
        let parsed = try #require(OpenSubtitlesEpisodeQuery("Suits S03E06"))
        #expect(!parsed.matches(parentTitle: "Suit", seasonNumber: 3, episodeNumber: 6, release: nil, fileName: "unknown"))
        #expect(!parsed.matches(parentTitle: nil, seasonNumber: nil, episodeNumber: nil, release: "Suits.S03E07", fileName: "unknown"))
        #expect(parsed.matches(parentTitle: nil, seasonNumber: nil, episodeNumber: nil, release: nil, fileName: "Suits.3x06.srt"))
    }

    @Test func downloadPersistsStableFileAndReusesWithoutSpendingQuota() async throws {
        let folder = try directory(); defer { try? FileManager.default.removeItem(at: folder) }
        var requests = 0
        let client = client(directory: folder, login: OpenSubtitlesLogin(token: "token", baseUrl: nil)) { request in
            requests += 1
            if request.url?.path == "/api/v1/download" {
                #expect(request.httpMethod == "POST")
                return (200, Data(#"{"link":"https://files.opensubtitles.com/file","remaining":4,"reset_time":"3 hours"}"#.utf8))
            }
            #expect(request.value(forHTTPHeaderField: "Api-Key") == nil)
            #expect(request.value(forHTTPHeaderField: "Authorization") == nil)
            return (200, Data(srt.utf8))
        }
        let first = try await client.download(subtitle)
        let second = try await client.download(subtitle)
        #expect(first.url.lastPathComponent == "opensubtitles-42.srt")
        #expect(first.url == second.url)
        #expect(first.remaining == 4)
        #expect(second.remaining == nil)
        #expect(requests == 2)
        #expect(try String(contentsOf: first.url) == srt)
    }

    @Test func invalidDownloadedContentIsNotPersisted() async throws {
        let folder = try directory(); defer { try? FileManager.default.removeItem(at: folder) }
        let client = client(directory: folder) { request in
            (200, Data((request.url?.path == "/api/v1/download" ? #"{"link":"https://files.opensubtitles.com/file"}"# : "<html>Error</html>").utf8))
        }
        await #expect(throws: OpenSubtitlesError.self) { try await client.download(subtitle) }
        #expect(try FileManager.default.contentsOfDirectory(atPath: folder.path).isEmpty)
    }

    @Test func savingBesideMediaReusesDownloadsAndPreservesExistingFiles() async throws {
        let folder = try directory(); defer { try? FileManager.default.removeItem(at: folder) }
        let cache = folder.appendingPathComponent("cache")
        let client = client(directory: cache) { request in
            (200, Data((request.url?.path == "/api/v1/download"
                ? #"{"link":"https://files.opensubtitles.com/file"}"# : srt).utf8))
        }
        let download = try await client.download(subtitle)
        let movie = folder.appendingPathComponent("Episode 1.mkv")
        try Data("video".utf8).write(to: movie)
        let existing = folder.appendingPathComponent("Episode 1.en.opensubtitles-42.srt")
        try Data("My edited subtitles".utf8).write(to: existing)
        let saved = try download.saveBesideMedia(movie, subtitle: subtitle)
        #expect(saved.lastPathComponent == "Episode 1.en.opensubtitles-42-2.srt")
        #expect(try String(contentsOf: existing) == "My edited subtitles")
        #expect(try String(contentsOf: movie) == "video")
        #expect(try String(contentsOf: saved) == srt)
        #expect(try download.saveBesideMedia(movie, subtitle: subtitle) == saved)
        #expect(FileManager.default.fileExists(atPath: download.url.path))
        // A failed copy must leave the cached download available without another API call.
        #expect(throws: (any Error).self) {
            try download.saveBesideMedia(folder.appendingPathComponent("missing/movie.mkv"), subtitle: subtitle)
        }
        #expect(try String(contentsOf: download.url) == srt)
        #expect(throws: OpenSubtitlesError.self) {
            try download.saveBesideMedia(URL(string: "https://example.com/movie.mkv")!, subtitle: subtitle)
        }
    }

    @Test func serviceErrorsExplainRecoveryWithoutRetrying() async throws {
        for (status, expected) in [(401, "API key"), (403, "API key"), (406, "3 hours"), (429, "Wait a moment")] {
            var requests = 0
            let client = client { _ in requests += 1; return (status, Data(#"{"reset_time":"3 hours"}"#.utf8)) }
            do {
                _ = try await client.search(media: media, query: "movie", language: "en", useHash: false)
                Issue.record("Expected HTTP \(status) to fail")
            } catch { #expect(error.localizedDescription.contains(expected)) }
            #expect(requests == 1)
        }
    }

    @Test func rejectedSignInDoesNotClaimAnExistingSessionExpired() async throws {
        let client = client { _ in (401, Data()) }
        do {
            _ = try await client.signIn(username: "user", password: "wrong")
            Issue.record("Expected sign-in to fail")
        } catch {
            #expect(error.localizedDescription.contains("username and password"))
            #expect(!error.localizedDescription.contains("expired"))
        }
    }

    @Test func onlyAuthenticatedAPIRejectionsInvalidateTheSession() async throws {
        let folder = try directory(); defer { try? FileManager.default.removeItem(at: folder) }
        for status in [401, 403, 429, 500] {
            let probe = AuthenticationProbe()
            let client = client(directory: folder, login: OpenSubtitlesLogin(token: "token", baseUrl: nil),
                                onAuthenticationFailure: { await probe.rejected() }) { _ in (status, Data()) }
            await #expect(throws: OpenSubtitlesError.self) {
                try await client.search(media: media, query: "movie", language: "en", useHash: false)
            }
            await #expect(throws: OpenSubtitlesError.self) { try await client.download(subtitle) }
            #expect(await probe.count == (status == 401 ? 2 : 0))
        }
        let probe = AuthenticationProbe()
        let anonymous = client(onAuthenticationFailure: { await probe.rejected() }) { _ in (401, Data()) }
        await #expect(throws: OpenSubtitlesError.self) {
            try await anonymous.search(media: media, query: "movie", language: "en", useHash: false)
        }
        await #expect(throws: OpenSubtitlesError.self) { try await anonymous.signIn(username: "user", password: "bad") }
        #expect(await probe.count == 0)
    }

    @Test func invalidLoginHostIsRejected() async throws {
        let client = client { _ in (200, Data(#"{"token":"test","base_url":"untrusted.example"}"#.utf8)) }
        await #expect(throws: OpenSubtitlesError.self) { try await client.signIn(username: "user", password: "password") }
    }

    @Test func cancelledSearchDoesNotSendARequest() async throws {
        let client = client { _ in Issue.record("Cancelled operation sent a request"); return (200, Data(#"{"data":[]}"#.utf8)) }
        let task = Task {
            withUnsafeCurrentTask { $0?.cancel() }
            return try await client.search(media: media, query: "movie", language: "en", useHash: false)
        }
        await #expect(throws: CancellationError.self) { try await task.value }
    }
}
