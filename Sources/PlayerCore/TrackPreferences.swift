import Foundation

/// A portable choice, independent of a file's track IDs, stream order, and codec.
public struct TrackPreference: Codable, Equatable {
    public let language: String
    public let name: String?
    public let forced: Bool
    public let hearingImpaired: Bool
    public let visualImpaired: Bool
    public let commentary: Bool

    public init?(track: MediaTrack) {
        guard let language = Self.normalizedLanguage(track.language) else { return nil }
        self.language = language
        name = track.name?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        forced = track.isForced
        hearingImpaired = track.isHearingImpaired
        visualImpaired = track.isVisualImpaired
        commentary = track.isCommentary
    }

    private static func normalizedLanguage(_ value: String?) -> String? {
        guard let value = value?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased(),
              !["", "und", "unknown", "zxx", "mul"].contains(value) else { return nil }
        // Canonicalize ISO 639-1/2 codes (en/eng, es/spa) without inventing a
        // language for untagged tracks. Region variants share a base language.
        let bibliographic = ["alb": "sqi", "arm": "hye", "baq": "eus", "bur": "mya", "chi": "zho",
                             "cze": "ces", "dut": "nld", "fre": "fra", "geo": "kat", "ger": "deu",
                             "gre": "ell", "ice": "isl", "mac": "mkd", "mao": "mri", "may": "msa",
                             "per": "fas", "rum": "ron", "slo": "slk", "tib": "bod", "wel": "cym"]
        return Locale.Language(identifier: bibliographic[value] ?? value).languageCode?.identifier(.alpha2)
    }

    public var summary: String {
        var parts = [Locale(identifier: "en").localizedString(forLanguageCode: language) ?? language]
        if forced { parts.append("Forced") }
        if hearingImpaired { parts.append("SDH/CC") }
        if visualImpaired { parts.append("Audio description") }
        if commentary { parts.append("Commentary") }
        return parts.joined(separator: " · ")
    }

    public func match(in tracks: [MediaTrack]) -> MediaTrack? {
        let candidates = tracks.filter {
            Self.normalizedLanguage($0.language) == language && $0.isForced == forced
                && $0.isHearingImpaired == hearingImpaired && $0.isVisualImpaired == visualImpaired
                && $0.isCommentary == commentary
        }
        // A title breaks ties, but need not be identical between releases.
        func rank(_ track: MediaTrack) -> Int {
            let sameName = name?.isEmpty == false
                && track.name?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() == name
            return (sameName ? 4 : 0) + (track.isDefault ? 2 : 0) + (track.selected ? 1 : 0)
        }
        return candidates.enumerated().max {
            let lhs = rank($0.element), rhs = rank($1.element)
            return lhs == rhs ? $0.offset > $1.offset : lhs < rhs
        }?.element
    }
}

public struct TrackPreferences: Codable, Equatable {
    public var audio: TrackPreference?
    public var subtitles: TrackPreference?
    public var subtitlesOff = false
    public init() {}

    public var isEmpty: Bool { audio == nil && subtitles == nil && !subtitlesOff }

    public mutating func rememberAudio(_ track: MediaTrack) {
        audio = TrackPreference(track: track)
    }

    public mutating func rememberSubtitles(_ track: MediaTrack?) {
        subtitlesOff = track == nil
        subtitles = track.flatMap(TrackPreference.init)
    }

    /// A file's saved choice wins; missing preferences leave mpv's default intact.
    public func audioID(in tracks: [MediaTrack], savedKey: String?) -> Int? {
        tracks.first(where: { $0.key == savedKey })?.id ?? audio?.match(in: tracks)?.id
    }

    public func subtitleID(in tracks: [MediaTrack], savedKey: String?) -> Int? {
        if savedKey == "off" { return 0 }
        if let saved = tracks.first(where: { $0.key == savedKey }) { return saved.id }
        if subtitlesOff { return 0 }
        return subtitles?.match(in: tracks)?.id
    }
}
