import Foundation

/// A series as returned by TVmaze. Every field except the identity is optional
/// because the API omits whatever it does not know.
public struct TVmazeShow: Decodable, Equatable, Identifiable, Sendable {
    public struct Rating: Decodable, Equatable, Sendable { public let average: Double? }
    public struct Channel: Decodable, Equatable, Sendable { public let name: String? }
    public struct Externals: Decodable, Equatable, Sendable { public let imdb: String?; public let thetvdb: Int? }
    public struct Image: Decodable, Equatable, Sendable { public let medium: String?; public let original: String? }

    public let id: Int
    public let name: String
    public let urlString: String?
    public let type: String?
    public let language: String?
    public let genres: [String]
    public let status: String?
    public let premiered: String?
    public let ended: String?
    public let runtime: Int?
    public let averageRuntime: Int?
    public let officialSite: String?
    public let rating: Rating?
    public let network: Channel?
    public let webChannel: Channel?
    public let externals: Externals?
    public let image: Image?
    public let summary: String?

    private enum CodingKeys: String, CodingKey {
        case id, name, type, language, genres, status, premiered, ended, runtime, averageRuntime
        case officialSite, rating, network, webChannel, externals, image, summary
        case urlString = "url"
    }

    public init(from decoder: Decoder) throws {
        let values = try decoder.container(keyedBy: CodingKeys.self)
        id = try values.decode(Int.self, forKey: .id)
        name = try values.decode(String.self, forKey: .name)
        urlString = try? values.decodeIfPresent(String.self, forKey: .urlString)
        type = try? values.decodeIfPresent(String.self, forKey: .type)
        language = try? values.decodeIfPresent(String.self, forKey: .language)
        genres = (try? values.decodeIfPresent([String].self, forKey: .genres)) ?? []
        status = try? values.decodeIfPresent(String.self, forKey: .status)
        premiered = try? values.decodeIfPresent(String.self, forKey: .premiered)
        ended = try? values.decodeIfPresent(String.self, forKey: .ended)
        runtime = try? values.decodeIfPresent(Int.self, forKey: .runtime)
        averageRuntime = try? values.decodeIfPresent(Int.self, forKey: .averageRuntime)
        officialSite = try? values.decodeIfPresent(String.self, forKey: .officialSite)
        rating = try? values.decodeIfPresent(Rating.self, forKey: .rating)
        network = try? values.decodeIfPresent(Channel.self, forKey: .network)
        webChannel = try? values.decodeIfPresent(Channel.self, forKey: .webChannel)
        externals = try? values.decodeIfPresent(Externals.self, forKey: .externals)
        image = try? values.decodeIfPresent(Image.self, forKey: .image)
        summary = try? values.decodeIfPresent(String.self, forKey: .summary)
    }

    public var url: URL? { urlString.flatMap(URL.init(string:)) }
    public var year: Int? { premiered.flatMap { Int($0.prefix(4)) } }
    public var channelName: String? { [network?.name, webChannel?.name].compactMap { $0 }.first { !$0.isEmpty } }
    public var plainSummary: String? { summary.map(TVmazeText.plain).flatMap { $0.isEmpty ? nil : $0 } }
    /// OpenSubtitles identifies IMDb titles by number, without the "tt" prefix.
    public var imdbNumericID: Int? {
        guard let imdb = externals?.imdb, imdb.hasPrefix("tt") else { return nil }
        return Int(imdb.dropFirst(2))
    }
}

public struct TVmazeEpisode: Decodable, Equatable, Identifiable, Sendable {
    public let id: Int
    public let name: String
    public let season: Int
    public let number: Int?
    public let type: String?
    public let airdate: String?
    public let airstamp: String?
    public let runtime: Int?
    public let summary: String?
    public let image: TVmazeShow.Image?
    public let airDate: Date?

    private enum CodingKeys: String, CodingKey { case id, name, season, number, type, airdate, airstamp, runtime, summary, image }

    public init(from decoder: Decoder) throws {
        let values = try decoder.container(keyedBy: CodingKeys.self)
        id = try values.decode(Int.self, forKey: .id)
        name = (try? values.decodeIfPresent(String.self, forKey: .name)) ?? ""
        season = try values.decode(Int.self, forKey: .season)
        number = try? values.decodeIfPresent(Int.self, forKey: .number)
        type = try? values.decodeIfPresent(String.self, forKey: .type)
        airdate = try? values.decodeIfPresent(String.self, forKey: .airdate)
        airstamp = try? values.decodeIfPresent(String.self, forKey: .airstamp)
        runtime = try? values.decodeIfPresent(Int.self, forKey: .runtime)
        summary = try? values.decodeIfPresent(String.self, forKey: .summary)
        image = try? values.decodeIfPresent(TVmazeShow.Image.self, forKey: .image)
        airDate = Self.date(airstamp: airstamp, airdate: airdate)
    }

    public var isRegular: Bool { (type ?? "regular") == "regular" && number != nil }
    public var plainSummary: String? { summary.map(TVmazeText.plain).flatMap { $0.isEmpty ? nil : $0 } }

    private static func date(airstamp: String?, airdate: String?) -> Date? {
        if let airstamp, let date = try? Date(airstamp, strategy: .iso8601) { return date }
        guard let airdate else { return nil }
        let parts = airdate.split(separator: "-").compactMap { Int($0) }
        guard parts.count == 3 else { return nil }
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "UTC")!
        return calendar.date(from: DateComponents(year: parts[0], month: parts[1], day: parts[2]))
    }
}

public struct TVmazeCastMember: Decodable, Equatable, Identifiable, Sendable {
    public struct Person: Decodable, Equatable, Sendable {
        public let id: Int
        public let name: String
        public let url: String?
        public let image: TVmazeShow.Image?
    }
    public struct Character: Decodable, Equatable, Sendable { public let name: String? }
    public let person: Person
    public let character: Character?
    public var id: Int { person.id }
    public var personURL: URL? { person.url.flatMap(URL.init(string:)) }
}

/// What a lookup may cost or return. Callers read these from settings.
public struct TVmazeOptions: Sendable, Equatable {
    public var highResolutionPosters = false
    public var matchAliases = false
    public init(highResolutionPosters: Bool = false, matchAliases: Bool = false) {
        self.highResolutionPosters = highResolutionPosters; self.matchAliases = matchAliases
    }
}

enum TVmazeText {
    /// TVmaze summaries are small HTML fragments.
    static func plain(_ html: String) -> String {
        var text = html.replacingOccurrences(of: "</p>", with: "\n").replacingOccurrences(of: "<br>", with: "\n")
            .replacingOccurrences(of: "<br />", with: "\n")
        text = text.replacingOccurrences(of: "<[^>]+>", with: "", options: .regularExpression)
        for (entity, value) in [("&amp;", "&"), ("&quot;", "\""), ("&#39;", "'"), ("&apos;", "'"), ("&lt;", "<"), ("&gt;", ">"),
                                ("&nbsp;", " "), ("&rsquo;", "’"), ("&lsquo;", "‘"), ("&ldquo;", "“"), ("&rdquo;", "”"),
                                ("&ndash;", "–"), ("&mdash;", "—"), ("&hellip;", "…")] {
            text = text.replacingOccurrences(of: entity, with: value)
        }
        text = text.replacingOccurrences(of: "[ \t]+", with: " ", options: .regularExpression)
            .replacingOccurrences(of: "\n[ \n]*", with: "\n", options: .regularExpression)
        return text.trimmingCharacters(in: .whitespacesAndNewlines)
    }
}
