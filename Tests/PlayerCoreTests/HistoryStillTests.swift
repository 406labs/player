import Foundation
import Testing
@testable import PlayerCore

@Suite(.serialized)
struct HistoryStillTests {
    private let directory = FileManager.default.temporaryDirectory.appendingPathComponent("history-stills-\(UUID().uuidString)")

    private func entry(position: Double, duration: Double) -> PlaybackHistoryEntry {
        PlaybackHistoryEntry(id: UUID(), url: URL(fileURLWithPath: "/Shows/S01E01.mkv"), lastPlayed: Date(),
                             position: position, duration: duration)
    }

    @Test func anUnfinishedFileIsSampledAtItsPositionAndAFinishedOneAtThirtyPercent() {
        #expect(HistoryStill.sampleTime(for: entry(position: 18 * 60 + 30, duration: 42 * 60)) == 1110)
        #expect(HistoryStill.sampleTime(for: entry(position: 42 * 60, duration: 42 * 60)) == 756)
    }

    @Test func aPositionNotPastOneSecondIsSampledAtThirtyPercent() {
        #expect(HistoryStill.sampleTime(for: entry(position: 0.5, duration: 600)) == 180)
    }

    /// A stand-in for ffmpeg that logs each run's output path, writes a fake JPEG there, then runs `tail`.
    private func fakeTool(tail: String = "") throws -> (tool: String, log: URL) {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let log = directory.appendingPathComponent("runs.log")
        let tool = directory.appendingPathComponent("ffmpeg")
        try """
        #!/bin/sh
        for out; do :; done
        echo "$out" >> '\(log.path)'
        printf '\\377\\330fake' > "$out"
        \(tail)
        """.write(to: tool, atomically: true, encoding: .utf8)
        try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: tool.path)
        return (tool.path, log)
    }

    private func runs(_ log: URL) -> [String] {
        ((try? String(contentsOf: log, encoding: .utf8)) ?? "").split(separator: "\n").map(String.init)
    }

    private func media() throws -> URL {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let file = directory.appendingPathComponent("Episode.mkv")
        try Data("video".utf8).write(to: file)
        return file
    }

    private static let ffmpeg = ["/usr/bin/ffmpeg", "/usr/local/bin/ffmpeg"].first { FileManager.default.isExecutableFile(atPath: $0) }

    @Test(.enabled(if: ffmpeg != nil, "needs ffmpeg to make a video"))
    func aFrameIsExtractedAsJPEGBytes() async throws {
        defer { try? FileManager.default.removeItem(at: directory) }
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let video = directory.appendingPathComponent("fixture.mkv")
        let encode = Process()
        encode.executableURL = URL(fileURLWithPath: Self.ffmpeg!)
        encode.arguments = ["-loglevel", "error", "-f", "lavfi", "-i", "testsrc=size=160x90:rate=10", "-t", "3", video.path]
        try encode.run(); encode.waitUntilExit()
        let bytes = try #require(await HistoryStill(ffmpeg: { Self.ffmpeg }).frame(media: video, time: 1.5))
        #expect(bytes.prefix(2) == Data([0xFF, 0xD8]))
        #expect(bytes.count > 100)
    }

    @Test func aSecondRequestForTheSameFrameIsServedFromTheCache() async throws {
        defer { try? FileManager.default.removeItem(at: directory) }
        let (tool, log) = try fakeTool()
        let file = try media()
        let stills = HistoryStill(ffmpeg: { tool })
        let first = await stills.frame(media: file, time: 12.4)
        let second = await stills.frame(media: file, time: 12.9)
        #expect(first == Data([0xFF, 0xD8]) + Data("fake".utf8))
        #expect(second == first)
        #expect(runs(log).count == 1)
    }

    @Test func anUnreadableFileReturnsNothingWithoutRunningTheTool() async throws {
        defer { try? FileManager.default.removeItem(at: directory) }
        let (tool, log) = try fakeTool()
        let stills = HistoryStill(ffmpeg: { tool })
        #expect(await stills.frame(media: directory.appendingPathComponent("missing.mkv"), time: 10) == nil)
        #expect(runs(log).isEmpty)
    }

    @Test func cancellingAnExtractionReturnsNothingAndLeavesNoTemporaryFile() async throws {
        defer { try? FileManager.default.removeItem(at: directory) }
        let (tool, log) = try fakeTool(tail: "exec sleep 30")
        let file = try media()
        let stills = HistoryStill(ffmpeg: { tool })
        let started = Date()
        let task = Task { await stills.frame(media: file, time: 10) }
        let deadline = Date().addingTimeInterval(10)
        while runs(log).isEmpty && Date() < deadline { try await Task.sleep(nanoseconds: 20_000_000) }
        let output = try #require(runs(log).first)
        #expect(FileManager.default.fileExists(atPath: output))
        task.cancel()
        #expect(await task.value == nil)
        #expect(Date().timeIntervalSince(started) < 3.5)
        #expect(!FileManager.default.fileExists(atPath: output))
    }

    @Test func aFailedRunReturnsNothingAndIsNotRetriedForTheSameFrame() async throws {
        defer { try? FileManager.default.removeItem(at: directory) }
        let (tool, log) = try fakeTool(tail: "exit 1")
        let file = try media()
        let stills = HistoryStill(ffmpeg: { tool })
        #expect(await stills.frame(media: file, time: 10) == nil)
        #expect(await stills.frame(media: file, time: 10) == nil)
        #expect(runs(log).count == 1)
    }

    @Test func cardFramesShareASecondWhileTimelineFramesKeepMilliseconds() async throws {
        defer { try? FileManager.default.removeItem(at: directory) }
        let (tool, log) = try fakeTool()
        let file = try media()
        let cards = HistoryStill(ffmpeg: { tool })
        #expect(await cards.frame(media: file, time: 10.25) != nil)
        #expect(await cards.frame(media: file, time: 10.5) != nil)
        #expect(runs(log).count == 1)
        let timeline = HistoryStill(ffmpeg: { tool }, precise: true)
        #expect(await timeline.frame(media: file, time: 10.25) != nil)
        #expect(await timeline.frame(media: file, time: 10.5) != nil)
        #expect(await timeline.frame(media: file, time: 10.5) != nil)
        #expect(runs(log).count == 3)
    }

    @Test func aHungRunIsStoppedAfterFourSecondsAndNotRetried() async throws {
        defer { try? FileManager.default.removeItem(at: directory) }
        let (tool, log) = try fakeTool(tail: "exec sleep 30")
        let file = try media()
        let stills = HistoryStill(ffmpeg: { tool })
        let started = Date()
        #expect(await stills.frame(media: file, time: 10) == nil)
        #expect(Date().timeIntervalSince(started) < 8)
        #expect(await stills.frame(media: file, time: 10) == nil)
        #expect(runs(log).count == 1)
    }

    @Test func aChangedFileIsTriedAgainAfterAFailure() async throws {
        defer { try? FileManager.default.removeItem(at: directory) }
        let (tool, log) = try fakeTool(tail: "exit 1")
        let file = try media()
        let stills = HistoryStill(ffmpeg: { tool })
        #expect(await stills.frame(media: file, time: 10) == nil)
        try Data("a longer video".utf8).write(to: file)
        #expect(await stills.frame(media: file, time: 10) == nil)
        #expect(runs(log).count == 2)
    }

    @Test func withoutFFmpegBesideTheAppOrOnTheSystemThereIsNoFrame() async throws {
        defer { try? FileManager.default.removeItem(at: directory) }
        let file = try media()
        let empty = directory.appendingPathComponent("empty", isDirectory: true)
        try FileManager.default.createDirectory(at: empty, withIntermediateDirectories: true)
        let stills = HistoryStill(ffmpeg: { ExternalTool.path("ffmpeg", in: [empty.path]) })
        #expect(await stills.frame(media: file, time: 10) == nil)
    }
}
