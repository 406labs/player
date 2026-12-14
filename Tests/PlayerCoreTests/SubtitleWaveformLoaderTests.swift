import Foundation
import Testing
@testable import PlayerCore

final class SubtitleWaveformLoaderTests {
    private let directory = FileManager.default.temporaryDirectory.appendingPathComponent("player-waveform-\(UUID().uuidString)")
    private static let ffmpeg = ["/usr/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/opt/homebrew/bin/ffmpeg"]
        .first { FileManager.default.isExecutableFile(atPath: $0) }

    init() throws { try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true) }
    deinit { try? FileManager.default.removeItem(at: directory) }

    private func audioTrack() -> MediaTrack { MediaTrack(["id": 1, "type": "audio", "selected": true, "ff-index": 0]) }

    /// Runs scheduled work until `done`, as decoding happens on a background queue.
    private func settle(_ scheduler: ManualScheduler, until done: () -> Bool) async throws {
        for _ in 0..<500 where !done() {
            try await Task.sleep(nanoseconds: 10_000_000)
            scheduler.advance(by: 0.2)
        }
    }

    /// 2 s of silence, 1 s of tone, 2 s of silence, 1 s of tone.
    private func toneFile() throws -> URL {
        let file = directory.appendingPathComponent("tones.wav")
        let encode = Process()
        encode.executableURL = URL(fileURLWithPath: Self.ffmpeg!)
        encode.arguments = ["-nostdin", "-v", "error", "-f", "lavfi", "-i",
                            "aevalsrc='if(between(t,2,3)+between(t,5,6),sin(2*PI*440*t),0)':s=8000:d=7", "-y", file.path]
        try encode.run(); encode.waitUntilExit()
        #expect(encode.terminationStatus == 0)
        return file
    }

    @Test(.enabled(if: ffmpeg != nil, "needs ffmpeg")) func decodesAWaveformWithItsSoundOnsets() async throws {
        let scheduler = ManualScheduler()
        let loader = SubtitleWaveformLoader(scheduler: scheduler, ffmpeg: { Self.ffmpeg })
        let file = try toneFile()
        loader.load(media: file, track: audioTrack(), start: 0, span: 10, audioDelay: 0.5)
        #expect(loader.loading)
        try await settle(scheduler) { loader.waveform != nil || loader.message != nil }
        let waveform = try #require(loader.waveform)
        #expect(loader.message == nil && !loader.loading)
        #expect(waveform.start == 0.5)
        #expect(waveform.onsets.contains { abs($0 - 2.5) < 0.1 })
        #expect(waveform.onsets.contains { abs($0 - 5.5) < 0.1 })
        #expect(loader.decodeRequestCount == 1)

        // A view inside the decoded section is served from the cache.
        loader.load(media: file, track: audioTrack(), start: 1, span: 10, audioDelay: 0.5)
        scheduler.advance(by: 1)
        #expect(loader.decodeRequestCount == 1)
    }

    @Test func rapidRequestsBecomeOneDecode() async throws {
        let scheduler = ManualScheduler()
        let tool = try fakeTool(tail: "exec sleep 30")
        let loader = SubtitleWaveformLoader(scheduler: scheduler, ffmpeg: { tool })
        let media = directory.appendingPathComponent("a.wav")
        try Data([0]).write(to: media)
        for start in [0.0, 400, 800] { loader.load(media: media, track: audioTrack(), start: start, span: 10, audioDelay: 0) }
        scheduler.advance(by: 0.2)
        #expect(loader.decodeRequestCount == 1)
        loader.cancel()
    }

    /// Cancelling ends the running ffmpeg promptly and delivers nothing.
    @Test func cancellingStopsTheDecoderQuickly() async throws {
        let scheduler = ManualScheduler()
        let started = directory.appendingPathComponent("started")
        let tool = try fakeTool(tail: ChildProcessTests.ignoringTerm + "touch '\(started.path)'; exec sleep 30")
        let loader = SubtitleWaveformLoader(scheduler: scheduler, ffmpeg: { tool })
        let media = directory.appendingPathComponent("a.wav")
        try Data([0]).write(to: media)
        loader.load(media: media, track: audioTrack(), start: 0, span: 10, audioDelay: 0)
        scheduler.advance(by: 0.2)
        try await settle(scheduler) { FileManager.default.fileExists(atPath: started.path) }
        let pid = try #require(Int32(String(contentsOf: directory.appendingPathComponent("pid"), encoding: .utf8)
            .trimmingCharacters(in: .whitespacesAndNewlines)))
        let cancelled = Date()
        loader.cancel()
        while running(pid) && Date().timeIntervalSince(cancelled) < 20 { try await Task.sleep(nanoseconds: 20_000_000) }
        #expect(!running(pid))
        #expect(Date().timeIntervalSince(cancelled) < 10)
        scheduler.advance(by: 1)
        #expect(loader.waveform == nil && !loader.loading)
    }

    @Test func explainsWhatIsMissing() {
        let scheduler = ManualScheduler()
        let media = directory.appendingPathComponent("a.wav")
        let noTool = SubtitleWaveformLoader(scheduler: scheduler, ffmpeg: { nil })
        noTool.load(media: media, track: audioTrack(), start: 0, span: 10, audioDelay: 0)
        #expect(noTool.message == "FFmpeg is required to show the audio waveform.")
        noTool.load(media: media, track: nil, start: 0, span: 10, audioDelay: 0)
        #expect(noTool.message == "Choose an audio track to show its waveform.")
    }

    /// A stand-in for ffmpeg that records its process id, then runs `tail`.
    private func fakeTool(tail: String) throws -> String {
        let tool = directory.appendingPathComponent("ffmpeg")
        try """
        #!/bin/sh
        echo $$ > '\(directory.appendingPathComponent("pid").path)'
        \(tail)
        """.write(to: tool, atomically: true, encoding: .utf8)
        try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: tool.path)
        return tool.path
    }

    private func running(_ pid: Int32) -> Bool {
        #if os(Linux)
        guard let status = try? String(contentsOfFile: "/proc/\(pid)/status", encoding: .utf8) else { return false }
        return !status.contains("State:\tZ")
        #else
        return kill(pid, 0) == 0
        #endif
    }
}
