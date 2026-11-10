import Foundation
import Darwin

public enum FinderTags {
    private static let attribute = "com.apple.metadata:_kMDItemUserTags"

    /// Keep the raw Finder tag strings, including their color suffixes.
    public static func markLastSeen(_ media: URL) throws {
        let files = try FileManager.default.contentsOfDirectory(at: media.deletingLastPathComponent(),
            includingPropertiesForKeys: [.isRegularFileKey, .isSymbolicLinkKey])
        var entries: [(URL, [String])] = []
        for file in files {
            let values = try file.resourceValues(forKeys: [.isRegularFileKey, .isSymbolicLinkKey])
            guard values.isRegularFile == true, values.isSymbolicLink != true else { continue }
            entries.append((file, try read(file)))
        }
        let movedTag = entries.flatMap { $0.1 }.first(where: isLastSeen) ?? "last-seen"
        // Make the new mark before removing the old one, so a failed write doesn't lose both.
        let oldTags = try read(media)
        if !oldTags.contains(where: isLastSeen) { try write(oldTags + [movedTag], to: media) }
        for (file, tags) in entries where file.standardizedFileURL != media.standardizedFileURL && tags.contains(where: isLastSeen) {
            try write(tags.filter { !isLastSeen($0) }, to: file)
        }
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
