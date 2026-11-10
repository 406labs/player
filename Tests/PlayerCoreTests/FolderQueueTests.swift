import Foundation
import Testing
@testable import PlayerCore

struct FolderQueueTests {
    @Test func naturalOrderAndMediaFiltering() throws {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: directory) }
        for name in ["Episode 10.mkv", "Episode 2.MKV", "Episode 1.mp4", "Song.flac", "notes.txt", "subtitles.srt", ".hidden.mp4"] {
            try Data().write(to: directory.appendingPathComponent(name))
        }
        try FileManager.default.createDirectory(at: directory.appendingPathComponent("Not a video.mkv"), withIntermediateDirectories: true)
        let queue = try FolderQueue(current: directory.appendingPathComponent("Episode 2.MKV"))
        #expect(queue.files.map(\.lastPathComponent) == ["Episode 1.mp4", "Episode 2.MKV", "Episode 10.mkv", "Song.flac"])
        #expect(queue.adjacent(-1)?.lastPathComponent == "Episode 1.mp4")
        #expect(queue.adjacent(1)?.lastPathComponent == "Episode 10.mkv")
        #expect(try FolderQueue(current: queue.files[0]).adjacent(-1) == nil)
        #expect(try FolderQueue(current: queue.files[3]).adjacent(1) == nil)
    }

    @Test func refreshHandlesDeletedCurrentAndNewSiblings() throws {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: directory) }
        let current = directory.appendingPathComponent("Episode 2.mkv")
        try Data().write(to: current)
        #expect(try FolderQueue(current: current).adjacent(1) == nil)
        try FileManager.default.removeItem(at: current)
        try Data().write(to: directory.appendingPathComponent("Episode 3.mkv"))
        #expect(try FolderQueue(current: current).adjacent(1)?.lastPathComponent == "Episode 3.mkv")
        #expect(try FolderQueue(current: current).adjacent(-1) == nil)
    }
}
