import Foundation

/// A temporary queue of local media beside the open file; never scans subfolders.
public struct FolderQueue {
    public static let mediaExtensions = ["mkv", "mp4", "m4v", "mov", "avi", "webm", "mpg", "mpeg", "ts", "m2ts", "wmv", "flv", "ogv", "mp3", "m4a", "aac", "flac", "wav", "aiff", "ogg", "opus"]
    public let files: [URL]
    public let currentIndex: Int

    public init(current: URL) throws {
        let current = current.standardizedFileURL
        let manager = FileManager.default
        let candidates = try manager.contentsOfDirectory(at: current.deletingLastPathComponent(),
            includingPropertiesForKeys: [.isRegularFileKey], options: [.skipsHiddenFiles])
        var files = candidates.filter {
            Self.mediaExtensions.contains($0.pathExtension.lowercased())
                && (try? $0.resourceValues(forKeys: [.isRegularFileKey]).isRegularFile) == true
                && manager.isReadableFile(atPath: $0.path)
        }.map(\.standardizedFileURL)
        // Retain the open file as an anchor even if hidden or deleted during playback.
        if !files.contains(current) { files.append(current) }
        files.sort {
            let comparison = $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent)
            return comparison == .orderedSame ? $0.path < $1.path : comparison == .orderedAscending
        }
        self.files = files
        currentIndex = files.firstIndex(of: current)!
    }

    public func adjacent(_ direction: Int) -> URL? {
        let index = currentIndex + direction
        return files.indices.contains(index) ? files[index] : nil
    }
}
