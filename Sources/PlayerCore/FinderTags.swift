#if os(macOS)
import Foundation
import Darwin

public enum FinderTagColor: Int, CaseIterable, Sendable {
    case none = 0, gray = 1, green = 2, purple = 3, blue = 4, yellow = 5, red = 6, orange = 7

    public var title: String {
        switch self {
        case .none: return "None"
        case .gray: return "Gray"
        case .green: return "Green"
        case .purple: return "Purple"
        case .blue: return "Blue"
        case .yellow: return "Yellow"
        case .red: return "Red"
        case .orange: return "Orange"
        }
    }
    var lastSeenTag: String { self == .none ? "last-seen" : "last-seen\n\(rawValue)" }
}

public enum FinderTags {
    private static let attribute = "com.apple.metadata:_kMDItemUserTags"

    /// Keep the raw Finder tag strings, including their color suffixes.
    public static func markLastSeen(_ media: URL, color: FinderTagColor = .blue) throws {
        let files = try FileManager.default.contentsOfDirectory(at: media.deletingLastPathComponent(),
            includingPropertiesForKeys: [.isRegularFileKey, .isSymbolicLinkKey])
        var entries: [(URL, [String])] = []
        for file in files {
            let values = try file.resourceValues(forKeys: [.isRegularFileKey, .isSymbolicLinkKey])
            guard values.isRegularFile == true, values.isSymbolicLink != true else { continue }
            entries.append((file, try read(file)))
        }
        // Make the new mark before removing the old one, so a failed write doesn't lose both.
        let oldTags = try read(media)
        let newTags = oldTags.filter { !isLastSeen($0) } + [color.lastSeenTag]
        try replaceLastSeen(oldTags, with: newTags, on: media)
        for (file, tags) in entries where file.standardizedFileURL != media.standardizedFileURL && tags.contains(where: isLastSeen) {
            try replaceLastSeen(tags, with: tags.filter { !isLastSeen($0) }, on: file)
        }
    }

    private static func replaceLastSeen(_ oldTags: [String], with tags: [String], on file: URL) throws {
        // Finder also reads the legacy kColor bits in FinderInfo. Leaving those behind
        // after removing a named tag makes its color reappear as a plain "Blue", etc.
        let infoAttribute = "com.apple.FinderInfo"
        var info = Data(count: 32)
        let size = info.withUnsafeMutableBytes { getxattr(file.path, infoAttribute, $0.baseAddress, 32, 0, 0) }
        if size < 0 && errno != ENOATTR { throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO) }
        if size == 32 {
            let legacyColor = Int((info[9] & 0x0e) >> 1)
            let belongedToLastSeen = oldTags.contains { isLastSeen($0) && tagColor($0) == legacyColor }
            let preservedByOtherTag = oldTags.contains { !isLastSeen($0) && tagColor($0) == legacyColor }
            if legacyColor != 0 && belongedToLastSeen && !preservedByOtherTag {
                // Change only the color bits, preserving all other Finder metadata.
                info[9] &= ~0x0e
                let result = info.withUnsafeBytes { setxattr(file.path, infoAttribute, $0.baseAddress, 32, 0, 0) }
                guard result == 0 else { throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO) }
            }
        }
        if oldTags != tags { try write(tags, to: file) }
    }

    private static func tagColor(_ tag: String) -> Int? {
        let parts = tag.components(separatedBy: "\n")
        return parts.count == 2 ? Int(parts[1]) : nil
    }

    private static func isLastSeen(_ tag: String) -> Bool { tag.components(separatedBy: "\n").first == "last-seen" }

    public static func read(_ file: URL) throws -> [String] {
        let size = getxattr(file.path, attribute, nil, 0, 0, 0)
        if size < 0 {
            if errno == ENOATTR { return [] }
            throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO)
        }
        if size == 0 { return [] }
        var data = Data(count: size)
        let count = data.withUnsafeMutableBytes { getxattr(file.path, attribute, $0.baseAddress, size, 0, 0) }
        guard count == size else { throw POSIXError(.EIO) }
        guard let tags = try PropertyListSerialization.propertyList(from: data, format: nil) as? [String] else {
            throw CocoaError(.propertyListReadCorrupt)
        }
        return tags
    }

    public static func write(_ tags: [String], to file: URL) throws {
        let data = try PropertyListSerialization.data(fromPropertyList: tags, format: .binary, options: 0)
        let result = data.withUnsafeBytes { setxattr(file.path, attribute, $0.baseAddress, data.count, 0, 0) }
        guard result == 0 else { throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO) }
    }
}
#endif
