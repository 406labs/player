import Foundation

public struct MediaTrack: Identifiable, Equatable {
    public let id: Int
    public let kind: String
    public let title: String
    public let key: String
    public let externalFile: String?
    public let streamIndex: Int?
    public let codec: String
    public let selected: Bool
    public let isAlbumArt: Bool
    public let language: String?
    public let name: String?
    public let isDefault: Bool
    public let isForced: Bool
    public let isHearingImpaired: Bool
    public let isVisualImpaired: Bool
    public let isCommentary: Bool

    public init(_ raw: [String: Any]) {
        id = raw["id"] as? Int ?? 0
        kind = raw["type"] as? String ?? ""
        externalFile = raw["external-filename"] as? String
        streamIndex = raw["ff-index"] as? Int
        selected = raw["selected"] as? Bool ?? false
        isAlbumArt = raw["albumart"] as? Bool == true
        let name = raw["title"] as? String
        self.name = name
        isDefault = raw["default"] as? Bool ?? false
        isForced = raw["forced"] as? Bool ?? false
        isHearingImpaired = raw["hearing-impaired"] as? Bool == true
            || name?.range(of: #"\b(SDH|CC|hearing.impaired)\b"#, options: [.regularExpression, .caseInsensitive]) != nil
        isVisualImpaired = raw["visual-impaired"] as? Bool == true
            || name?.range(of: #"\b(audio.description|descriptive.audio)\b"#, options: [.regularExpression, .caseInsensitive]) != nil
        isCommentary = raw["commentary"] as? Bool == true
            || name?.range(of: #"\bcommentary\b"#, options: [.regularExpression, .caseInsensitive]) != nil
        let language = raw["lang"] as? String
        self.language = language
        codec = raw["codec"] as? String ?? ""
        let fallback = "\(kind == "sub" ? "Subtitle" : "Audio") \(id)"

        // Display labels can change; existing per-track timing and selection keys must not.
        let legacyTitle = [name, language].compactMap { $0 }.filter { !$0.isEmpty }.joined(separator: " · ")
        if let path = externalFile { key = "external:\(URL(fileURLWithPath: path).standardizedFileURL.path)" }
        else { key = "embedded:\(streamIndex ?? id):\(codec):\(legacyTitle.isEmpty ? fallback : legacyTitle)" }

        let cleanedName = name?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
        let genericNames: Set<String> = ["", "srt", "subrip", "ass", "ssa", "vtt", "webvtt", "sub", "subtitle", "subtitles", "audio", codec.lowercased()]
        let descriptiveName = genericNames.contains(cleanedName.lowercased()) ? nil : cleanedName
        let fileName = externalFile.map { URL(fileURLWithPath: $0).lastPathComponent }
        let languageCode = language?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
        let languageName = ["", "und", "unknown"].contains(languageCode.lowercased()) ? nil
            : Locale(identifier: "en").localizedString(forLanguageCode: languageCode)
        var parts = [languageName, descriptiveName ?? fileName ?? fallback].compactMap { $0 }
        if !codec.isEmpty && externalFile == nil { parts.append(codec.uppercased()) }
        if raw["forced"] as? Bool == true { parts.append("Forced") }
        title = parts.joined(separator: " · ")
    }
}
