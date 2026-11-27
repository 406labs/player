import Foundation

/// A season and episode number. Season 0 holds specials.
public struct EpisodeRef: Hashable, Comparable, Sendable {
    public let season: Int
    public let number: Int
    public init(season: Int, number: Int) { self.season = season; self.number = number }
    public static func < (lhs: Self, rhs: Self) -> Bool { (lhs.season, lhs.number) < (rhs.season, rhs.number) }
    public var label: String { String(format: "S%02dE%02d", season, number) }
}

/// Reads the episode numbers a filename claims, including multi-episode files
/// such as `S01E01E02`, `S01E01-E02`, and `S01E01-02`.
public enum EpisodeNumbers {
    private static let tag = try! NSRegularExpression(
        pattern: #"(?i)(?<![\p{L}\p{N}])(?:s(\d{1,2})[ ._-]*e(\d{1,3})|(\d{1,2})x(\d{1,3}))"#)
    private static let continuation = try! NSRegularExpression(
        pattern: #"^(?:[ ._]?-?[ ._]?[eE]|[ ._]?[-–][ ._]?)(\d{1,3})(?![\p{L}\p{N}])"#)

    public static func parse(_ filename: String) -> [EpisodeRef] {
        guard let match = tag.firstMatch(in: filename, range: NSRange(filename.startIndex..., in: filename)),
              let whole = Range(match.range, in: filename) else { return [] }
        let group = match.range(at: 1).location == NSNotFound ? 3 : 1
        guard let seasonRange = Range(match.range(at: group), in: filename), let numberRange = Range(match.range(at: group + 1), in: filename),
              let season = Int(filename[seasonRange]), let first = Int(filename[numberRange]) else { return [] }
        var numbers = [first]
        var rest = String(filename[whole.upperBound...])
        while numbers.count < 8,
              let next = continuation.firstMatch(in: rest, range: NSRange(rest.startIndex..., in: rest)),
              let digits = Range(next.range(at: 1), in: rest), let value = Int(rest[digits]),
              let consumed = Range(next.range, in: rest) {
            // "E01-E03" is a range; "E01E02" only ever adds the very next episode.
            let isRange = rest[consumed].contains { $0 == "-" || $0 == "–" }
            let last = numbers.last!
            if value == last + 1 { numbers.append(value) }
            else if isRange, value > last, value - last <= 7 { numbers.append(contentsOf: (last + 1)...value) }
            else { break }
            rest = String(rest[consumed.upperBound...])
        }
        // The tag must end at a boundary, as in OpenSubtitlesEpisodeQuery.
        if let following = rest.first, following.isLetter || following.isNumber { return [] }
        return numbers.map { EpisodeRef(season: season, number: $0) }
    }
}

public enum EpisodeNavigation: Equatable, Sendable {
    case file(URL)
    /// The current file is the last (or first) known episode.
    case none
    /// The current file could not be identified, so name order applies.
    case unavailable
}

public struct SeasonProgress: Equatable, Sendable, Identifiable {
    public let season: Int
    public let watched: Int
    public let total: Int
    public var id: Int { season }
}

/// An authoritative episode list with the questions Player asks of it.
public struct EpisodeCatalog: Sendable {
    public let episodes: [TVmazeEpisode]
    private let regular: [EpisodeRef: TVmazeEpisode]
    private let specials: [TVmazeEpisode]

    public init(_ episodes: [TVmazeEpisode]) {
        self.episodes = episodes
        var regular: [EpisodeRef: TVmazeEpisode] = [:]
        for episode in episodes where episode.isRegular {
            regular[EpisodeRef(season: episode.season, number: episode.number!)] = episode
        }
        self.regular = regular
        specials = episodes.filter { !$0.isRegular }.sorted {
            ($0.airDate ?? .distantFuture, $0.id) < ($1.airDate ?? .distantFuture, $1.id)
        }
    }

    public var isEmpty: Bool { episodes.isEmpty }

    /// Season 0 means the nth special in air order.
    public func episode(_ ref: EpisodeRef) -> TVmazeEpisode? {
        if ref.season == 0 { return specials.indices.contains(ref.number - 1) ? specials[ref.number - 1] : nil }
        return regular[ref]
    }

    public func hasAired(_ episode: TVmazeEpisode, at date: Date = Date()) -> Bool {
        guard let aired = episode.airDate else { return false }
        return aired <= date
    }

    /// Episode numbers a file stands for: its own tags, or a unique episode title in its name.
    public func refs(for url: URL, showTitle: String) -> [EpisodeRef] {
        let name = url.deletingPathExtension().lastPathComponent
        let tagged = EpisodeNumbers.parse(name).filter { episode($0) != nil }
        if !tagged.isEmpty { return tagged }
        guard EpisodeNumbers.parse(name).isEmpty else { return [] }
        return titleMatch(in: name, showTitle: showTitle).map { [$0] } ?? []
    }

    private func titleMatch(in filename: String, showTitle: String) -> EpisodeRef? {
        var words = Self.words(filename)
        let show = Self.words(showTitle)
        if !show.isEmpty, Array(words.prefix(show.count)) == show { words.removeFirst(show.count) }
        guard !words.isEmpty else { return nil }
        var best: (ref: EpisodeRef, length: Int)?
        var tied = false
        for (ref, episode) in regular {
            let title = Self.words(episode.name)
            guard title.count >= 2 || (title.first?.count ?? 0) >= 5, Self.contains(words, title) else { continue }
            let length = title.joined().count
            if let current = best, length <= current.length { tied = tied || length == current.length; continue }
            best = (ref, length); tied = false
        }
        return tied ? nil : best?.ref
    }

    private static func contains(_ haystack: [String], _ needle: [String]) -> Bool {
        guard !needle.isEmpty, haystack.count >= needle.count else { return false }
        return (0...(haystack.count - needle.count)).contains { Array(haystack[$0..<($0 + needle.count)]) == needle }
    }

    private static func words(_ text: String) -> [String] {
        text.folding(options: [.caseInsensitive, .diacriticInsensitive], locale: Locale(identifier: "en_US_POSIX"))
            .split(whereSeparator: { !$0.isLetter && !$0.isNumber }).map(String.init)
    }

    /// Next or previous file in episode order, ignoring how the files happen to sort by name.
    public func navigate(from current: URL, in files: [URL], direction: Int, showTitle: String) -> EpisodeNavigation {
        guard direction == 1 || direction == -1, let index = files.firstIndex(of: current) else { return .unavailable }
        let identified = files.compactMap { file -> (file: URL, low: EpisodeRef, high: EpisodeRef)? in
            let refs = refs(for: file, showTitle: showTitle)
            guard let low = refs.min(), let high = refs.max() else { return nil }
            return (file, low, high)
        }
        guard let here = identified.first(where: { $0.file == current }) else { return .unavailable }
        let candidates = identified.filter { $0.file != current }
        let target = direction > 0
            ? candidates.filter { $0.low > here.high }.min { $0.low < $1.low }
            : candidates.filter { $0.high < here.low }.max { $0.high < $1.high }
        if let target { return .file(target.file) }
        // Extras that carry no episode number keep their place after the last episode.
        let neighbor = files.indices.contains(index + direction) ? files[index + direction] : nil
        if let neighbor, !identified.contains(where: { $0.file == neighbor }) { return .file(neighbor) }
        return .none
    }

    /// Aired regular episodes absent from the folder, limited to seasons the folder contains.
    public func missing(in files: [URL], showTitle: String, now: Date = Date()) -> [EpisodeRef] {
        let present = Set(files.flatMap { refs(for: $0, showTitle: showTitle) })
        let seasons = Set(present.map(\.season)).subtracting([0])
        return regular.filter { ref, episode in
            seasons.contains(ref.season) && hasAired(episode, at: now) && !present.contains(ref)
        }.keys.sorted()
    }

    /// Watched and aired episode counts for each season that has a file in the folder.
    public func seasonProgress(files: [URL], finished: Set<URL>, showTitle: String, now: Date = Date()) -> [SeasonProgress] {
        let present = Set(files.flatMap { refs(for: $0, showTitle: showTitle) })
        let watched = Set(files.filter(finished.contains).flatMap { refs(for: $0, showTitle: showTitle) })
        return Set(present.map(\.season)).subtracting([0]).sorted().compactMap { season in
            let aired = regular.filter { $0.key.season == season && hasAired($0.value, at: now) }
            guard !aired.isEmpty else { return nil }
            return SeasonProgress(season: season, watched: aired.keys.filter(watched.contains).count, total: aired.count)
        }
    }
}
