import Foundation
#if canImport(FoundationNetworking)
import FoundationNetworking
#endif

public enum OpenSubtitlesError: LocalizedError {
    case message(String)
    public var errorDescription: String? { if case .message(let text) = self { return text }; return nil }
}

public enum OpenSubtitlesHash {
    public static func compute(_ url: URL) throws -> String? {
        let file = try FileHandle(forReadingFrom: url)
        defer { try? file.close() }
        let size = try file.seekToEnd()
        guard size >= 131_072 else { return nil }
        var hash = size
        for offset in [UInt64(0), size - 65_536] {
            try Task.checkCancellation()
            try file.seek(toOffset: offset)
            guard let data = try file.read(upToCount: 65_536), data.count == 65_536 else {
                throw OpenSubtitlesError.message("Could not fingerprint this video. Try searching by title.")
            }
            for index in stride(from: 0, to: data.count, by: 8) {
                var word: UInt64 = 0
                for byte in 0..<8 { word |= UInt64(data[index + byte]) << (byte * 8) }
                hash = hash &+ word
            }
        }
        return String(format: "%016llx", hash)
    }
}

public struct OnlineSubtitle: Identifiable, Sendable {
    public let id: Int
    public let name: String
    public let release: String
    public let language: String
    public let hashMatch: Bool
    public let hearingImpaired: Bool
    public let downloads: Int
}

/// What TVmaze says about the series a search is for. It sharpens the query
/// (corrected name, IMDb id) and the result filter (alternate titles).
public struct SubtitleShowHints: Sendable, Equatable {
    public let name: String
    public let imdbID: Int?
    public let sourceTitle: String
    public let alternateTitles: [String]
    public init(name: String, imdbID: Int?, sourceTitle: String, alternateTitles: [String] = []) {
        self.name = name; self.imdbID = imdbID; self.sourceTitle = sourceTitle; self.alternateTitles = alternateTitles
    }

    /// The hints describe the series being searched only if the query still names it.
    func applies(to title: String) -> Bool {
        let wanted = TVmazeQuery.normalize(title)
        return ([name, sourceTitle] + alternateTitles).contains { TVmazeQuery.normalize($0) == wanted }
    }
}

public struct OpenSubtitlesLogin: Codable, Sendable {
    public let token: String
    public let baseUrl: String?
}

public struct SubtitleDownload: Sendable {
    public let url: URL
    public let remaining: Int?
    public let resetTime: String?

    public func saveBesideMedia(_ media: URL, subtitle: OnlineSubtitle) throws -> URL {
        guard media.isFileURL else {
            throw OpenSubtitlesError.message("Saving beside media requires a local media file.")
        }
        let data = try Data(contentsOf: url)
        let language = subtitle.language.lowercased().filter { $0.isASCII && ($0.isLetter || $0.isNumber || $0 == "-") }
        let name = "\(media.deletingPathExtension().lastPathComponent).\(language.isEmpty ? "und" : language).opensubtitles-\(subtitle.id)"
        for index in 1...1000 {
            try Task.checkCancellation()
            let suffix = index == 1 ? "" : "-\(index)"
            let target = media.deletingLastPathComponent().appendingPathComponent("\(name)\(suffix).srt")
            if (try? Data(contentsOf: target)) == data { return target }
            do {
                try data.write(to: target, options: .withoutOverwriting)
                return target
            } catch CocoaError.fileWriteFileExists { continue }
        }
        throw OpenSubtitlesError.message("Too many subtitle files with this name already exist beside the media.")
    }
}

// Keep API credentials on the original host even if a server redirects a request.
private final class SubtitleRedirectPolicy: NSObject, URLSessionTaskDelegate, @unchecked Sendable {
    func urlSession(_ session: URLSession, task: URLSessionTask,
                    willPerformHTTPRedirection response: HTTPURLResponse, newRequest request: URLRequest,
                    completionHandler: @escaping (URLRequest?) -> Void) {
        let safe = request.url?.scheme == "https" && request.url?.host == task.originalRequest?.url?.host
        completionHandler(safe ? request : nil)
    }
}

public actor OpenSubtitlesClient {
    private let apiKey: String
    private let login: OpenSubtitlesLogin?
    private let session: URLSession
    private let ownsSession: Bool
    private let directory: URL
    private let decoder: JSONDecoder
    private let onAuthenticationFailure: (@Sendable () async -> Void)?

    public init(apiKey: String, login: OpenSubtitlesLogin? = nil, session: URLSession? = nil, directory: URL? = nil,
                onAuthenticationFailure: (@Sendable () async -> Void)? = nil) {
        self.apiKey = apiKey; self.login = login
        self.onAuthenticationFailure = onAuthenticationFailure
        ownsSession = session == nil
        let configuration = URLSessionConfiguration.ephemeral
        configuration.timeoutIntervalForRequest = 30
        configuration.timeoutIntervalForResource = 60
        self.session = session ?? URLSession(configuration: configuration, delegate: SubtitleRedirectPolicy(), delegateQueue: nil)
        self.directory = directory ?? FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Player/Subtitles", isDirectory: true)
        decoder = JSONDecoder(); decoder.keyDecodingStrategy = .convertFromSnakeCase
    }

    deinit { if ownsSession { session.invalidateAndCancel() } }

    private func request(_ path: String, query: [String: String] = [:], body: [String: Any]? = nil) throws -> URLRequest {
        guard !apiKey.isEmpty else { throw OpenSubtitlesError.message("Add your API key in Settings → Integrations → OpenSubtitles.") }
        let host = login?.baseUrl ?? "api.opensubtitles.com"
        guard ["api.opensubtitles.com", "vip-api.opensubtitles.com"].contains(host) else {
            throw OpenSubtitlesError.message("OpenSubtitles returned an unsupported API host. Sign in again.")
        }
        var components = URLComponents(string: "https://\(host)/api/v1/\(path)")!
        if !query.isEmpty {
            components.queryItems = query.sorted { $0.key < $1.key }.map { URLQueryItem(name: $0.key, value: $0.value.lowercased()) }
            // The API canonicalizes spaces as +; preserve literal plus signs in titles.
            components.percentEncodedQuery = components.percentEncodedQuery?
                .replacingOccurrences(of: "+", with: "%2B").replacingOccurrences(of: "%20", with: "+")
        }
        var request = URLRequest(url: components.url!)
        request.setValue(apiKey, forHTTPHeaderField: "Api-Key")
        request.setValue("Player v1.0", forHTTPHeaderField: "User-Agent")
        request.setValue("application/json", forHTTPHeaderField: "Accept")
        if let login { request.setValue("Bearer \(login.token)", forHTTPHeaderField: "Authorization") }
        if let body {
            request.httpMethod = "POST"
            request.httpBody = try JSONSerialization.data(withJSONObject: body)
            request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        }
        return request
    }

    private func response<T: Decodable>(_ request: URLRequest) async throws -> T {
        let (data, response) = try await session.data(for: request)
        try Task.checkCancellation()
        guard let http = response as? HTTPURLResponse else { throw OpenSubtitlesError.message("OpenSubtitles returned an invalid response.") }
        switch http.statusCode {
        case 200..<300: break
        case 401:
            if request.url?.lastPathComponent == "login" {
                throw OpenSubtitlesError.message("OpenSubtitles sign-in failed. Check your username and password, and your API key.")
            }
            if login != nil {
                await onAuthenticationFailure?()
                throw OpenSubtitlesError.message("OpenSubtitles rejected your session. Sign in again in Settings.")
            }
            throw OpenSubtitlesError.message("OpenSubtitles rejected this request. Check your API key in Settings.")
        case 403: throw OpenSubtitlesError.message("OpenSubtitles denied access. Check your API key and account in Settings.")
        case 406:
            let info = try? decoder.decode(APIMessage.self, from: data)
            throw OpenSubtitlesError.message("Your download allowance is exhausted." + (info?.resetTime.map { " Resets in \($0)." } ?? " Try again after the daily reset."))
        case 429: throw OpenSubtitlesError.message("OpenSubtitles is receiving too many requests. Wait a moment before trying again.")
        default: throw OpenSubtitlesError.message("OpenSubtitles request failed (HTTP \(http.statusCode)). Try again later.")
        }
        return try decoder.decode(T.self, from: data)
    }

    public func signIn(username: String, password: String) async throws -> OpenSubtitlesLogin {
        let result: OpenSubtitlesLogin = try await response(request("login", body: ["username": username, "password": password]))
        guard !result.token.isEmpty, [nil, "api.opensubtitles.com", "vip-api.opensubtitles.com"].contains(result.baseUrl) else {
            throw OpenSubtitlesError.message("OpenSubtitles returned an invalid login response.")
        }
        return result
    }

    public func search(media: URL, query: String, language: String, useHash: Bool, page: Int = 1,
                       hints: SubtitleShowHints? = nil) async throws -> (items: [OnlineSubtitle], pages: Int) {
        var parameters = ["languages": language, "page": String(page)]
        let query = query.trimmingCharacters(in: .whitespacesAndNewlines)
        let episode = OpenSubtitlesEpisodeQuery(query)
        let hints = episode.flatMap { episode in hints.flatMap { $0.applies(to: episode.title) ? $0 : nil } }
        if let episode {
            parameters["query"] = hints?.name ?? episode.title
            if let imdb = hints?.imdbID { parameters["parent_imdb_id"] = String(imdb) }
            parameters["season_number"] = String(episode.season)
            parameters["episode_number"] = String(episode.episode)
            parameters["type"] = "episode"
        } else if !query.isEmpty { parameters["query"] = query }
        if useHash, let hash = try? OpenSubtitlesHash.compute(media) { parameters["moviehash"] = hash }
        try Task.checkCancellation()
        guard parameters["query"] != nil || parameters["moviehash"] != nil else {
            throw OpenSubtitlesError.message("Enter a movie or episode title to search.")
        }
        let result: SearchResponse = try await response(request("subtitles", query: parameters))
        let items = result.data.flatMap { entry in
            let a = entry.attributes
            return a.files.filter { file in
                guard let episode else { return true }
                return Self.accepts(episode, hints: hints, details: a.featureDetails, release: a.release, fileName: file.fileName)
            }.map { file in
                OnlineSubtitle(id: file.fileId, name: file.fileName, release: a.release ?? file.fileName,
                               language: a.language, hashMatch: a.moviehashMatch ?? false,
                               hearingImpaired: a.hearingImpaired ?? false, downloads: a.downloadCount ?? 0)
            }
        }.sorted { $0.hashMatch != $1.hashMatch ? $0.hashMatch : $0.downloads > $1.downloads }
        var seen = Set<Int>()
        return (items.filter { seen.insert($0.id).inserted }, result.totalPages ?? 1)
    }

    private static func accepts(_ episode: OpenSubtitlesEpisodeQuery, hints: SubtitleShowHints?,
                                details: SearchResponse.Entry.Attributes.FeatureDetails?, release: String?, fileName: String) -> Bool {
        // A series id from TVmaze settles the title; the episode must still agree.
        if let imdb = hints?.imdbID, details?.parentImdbId == imdb {
            let seasonAgrees = details?.seasonNumber.map { $0 == episode.season } ?? true
            let episodeAgrees = details?.episodeNumber.map { $0 == episode.episode } ?? true
            return seasonAgrees && episodeAgrees
        }
        var names: [String] = [episode.title]
        if let hints { names += [hints.name, hints.sourceTitle]; names += hints.alternateTitles }
        return names.contains { name in
            episode.retitled(name).matches(parentTitle: details?.parentTitle, seasonNumber: details?.seasonNumber,
                                           episodeNumber: details?.episodeNumber, release: release, fileName: fileName)
        }
    }

    public func download(_ subtitle: OnlineSubtitle) async throws -> SubtitleDownload {
        let target = directory.appendingPathComponent("opensubtitles-\(subtitle.id).srt")
        if let data = try? Data(contentsOf: target), Self.validSubtitle(data) {
            return SubtitleDownload(url: target, remaining: nil, resetTime: nil)
        }
        let info: DownloadResponse = try await response(request("download", body: ["file_id": subtitle.id, "sub_format": "srt"]))
        guard let url = URL(string: info.link), url.scheme == "https", url.host != nil, url.user == nil, url.password == nil else {
            throw OpenSubtitlesError.message("OpenSubtitles returned an invalid download link.")
        }
        // File requests deliberately carry neither the API key nor the account token.
        var request = URLRequest(url: url)
        request.setValue("Player v1.0", forHTTPHeaderField: "User-Agent")
        #if canImport(FoundationNetworking)
        // swift-corelibs URLSession has no byte stream; check the size after the download.
        let (data, response) = try await session.data(for: request)
        if data.count > 5_000_000 { throw OpenSubtitlesError.message("The downloaded subtitle is too large.") }
        #else
        let (bytes, response) = try await session.bytes(for: request)
        #endif
        guard let http = response as? HTTPURLResponse, (200..<300).contains(http.statusCode) else {
            throw OpenSubtitlesError.message("The subtitle file could not be downloaded. Try again.")
        }
        #if !canImport(FoundationNetworking)
        var data = Data()
        for try await byte in bytes {
            if data.count >= 5_000_000 { throw OpenSubtitlesError.message("The downloaded subtitle is too large.") }
            data.append(byte)
        }
        #endif
        try Task.checkCancellation()
        guard Self.validSubtitle(data) else { throw OpenSubtitlesError.message("The download did not contain readable subtitles.") }
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try data.write(to: target, options: .atomic)
        return SubtitleDownload(url: target, remaining: info.remaining, resetTime: info.resetTime)
    }

    private static func validSubtitle(_ data: Data) -> Bool {
        guard data.count <= 5_000_000, let text = Subtitles.decode(data) else { return false }
        return !Subtitles.parse(text).isEmpty
    }

    private struct APIMessage: Decodable { let resetTime: String? }
    private struct DownloadResponse: Decodable { let link: String; let remaining: Int?; let resetTime: String? }
    private struct SearchResponse: Decodable {
        let totalPages: Int?
        let data: [Entry]
        struct Entry: Decodable {
            let attributes: Attributes
            struct Attributes: Decodable {
                let language: String
                let release: String?
                let moviehashMatch: Bool?
                let hearingImpaired: Bool?
                let downloadCount: Int?
                let featureDetails: FeatureDetails?
                let files: [File]
                struct File: Decodable { let fileId: Int; let fileName: String }
                struct FeatureDetails: Decodable {
                    let parentTitle: String?
                    let parentImdbId: Int?
                    let seasonNumber: Int?
                    let episodeNumber: Int?
                }
            }
        }
    }
}
