import Foundation

/// Split a release-style episode query into the series name and explicit episode filters.
struct OpenSubtitlesEpisodeQuery {
    let title: String
    let season: Int
    let episode: Int
    let suffix: String

    private init(title: String, season: Int, episode: Int, suffix: String) {
        self.title = title; self.season = season; self.episode = episode; self.suffix = suffix
    }

    func retitled(_ title: String) -> Self { Self(title: title, season: season, episode: episode, suffix: suffix) }

    init?(_ query: String, fallbackTitle: String? = nil) {
        let pattern = #"(?i)(?<![\p{L}\p{N}])(?:s(\d{1,2})[ ._-]*e(\d{1,3})|(\d{1,2})x(\d{1,3}))(?![\p{L}\p{N}])"#
        guard let expression = try? NSRegularExpression(pattern: pattern),
              let match = expression.firstMatch(in: query, range: NSRange(query.startIndex..., in: query)),
              let range = Range(match.range, in: query) else { return nil }
        let seasonGroup = match.range(at: 1).location == NSNotFound ? 3 : 1
        guard let seasonRange = Range(match.range(at: seasonGroup), in: query),
              let episodeRange = Range(match.range(at: seasonGroup + 1), in: query),
              let season = Int(query[seasonRange]), let episode = Int(query[episodeRange]) else { return nil }
        let title = String(query[..<range.lowerBound])
            .replacingOccurrences(of: ".", with: " ").replacingOccurrences(of: "_", with: " ")
            .trimmingCharacters(in: .whitespacesAndNewlines.union(CharacterSet(charactersIn: "-")))
        let resolved = Self.words(title).isEmpty ? fallbackTitle : title
        guard let resolved, !resolved.isEmpty else { return nil }
        self.title = resolved; self.season = season; self.episode = episode
        suffix = String(query[range.upperBound...]).trimmingCharacters(in: CharacterSet(charactersIn: " ._-–—"))
    }

    func matches(parentTitle: String?, seasonNumber: Int?, episodeNumber: Int?, release: String?, fileName: String) -> Bool {
        // A hash supplied by an uploader must not override contradictory episode metadata.
        if let seasonNumber, seasonNumber != season { return false }
        if let episodeNumber, episodeNumber != episode { return false }
        if let parentTitle, !Self.words(parentTitle).isEmpty {
            return titleMatches(parentTitle)
        }
        // Older records sometimes omit feature details. Use the series prefix of the
        // release/filename, never a substring of an episode title (e.g. "Chanel Suit").
        return [release, fileName].compactMap { $0 }.contains { candidate in
            guard let parsed = Self(candidate) else { return false }
            return parsed.season == season && parsed.episode == episode && titleMatches(parsed.title)
        }
    }

    private func titleMatches(_ candidate: String) -> Bool {
        let expected = Self.words(title)
        return Array(Self.words(candidate).prefix(expected.count)) == expected
    }

    private static func words(_ text: String) -> [String] {
        text.folding(options: [.caseInsensitive, .diacriticInsensitive], locale: Locale(identifier: "en_US_POSIX"))
            .split(whereSeparator: { !$0.isLetter && !$0.isNumber }).map(String.init)
    }
}
