import Foundation
import Testing
@testable import PlayerCore

struct ClipExportTests {
    private let source = ClipExportSource(media: URL(fileURLWithPath: "/tmp/source.mkv"), duration: 10, videoStream: 0, audioStream: 2)
    private let directory = URL(fileURLWithPath: "/tmp")

    @Test func validatesRangesNamesAndAvailableStreams() throws {
        for (start, end) in [(-1.0, 2.0), (2, 2), (4, 2), (1, 11), (.nan, 2), (1, .infinity)] {
            #expect(throws: Error.self) { try ClipExportRequest(source: source, start: start, end: end, mode: .joined, directory: directory, name: "Clip") }
        }
        for name in ["", "../clip", "..", ".hidden", "clip/name", "clip:name", "clip\nname"] {
            #expect(throws: Error.self) { try ClipExportRequest(source: source, start: 1, end: 2, mode: .joined, directory: directory, name: name) }
        }
        let audio = ClipExportSource(media: source.media, duration: 10, videoStream: nil, audioStream: 0)
        #expect(audio.modes == [.audio])
        #expect(throws: Error.self) { try ClipExportRequest(source: audio, start: 1, end: 2, mode: .separate, directory: directory, name: "Clip") }
        let silent = ClipExportSource(media: source.media, duration: 10, videoStream: 0, audioStream: nil)
        #expect(silent.modes == [.video])
        #expect(try ClipExportRequest(source: source, start: 0, end: 10, mode: .joined, directory: directory, name: " Clip ").name == "Clip")
        let imageSub = ClipExportSubtitle(file: source.media, stream: 3, codec: "hdmv_pgs_subtitle")
        #expect(throws: Error.self) { try ClipExportRequest(source: source, start: 1, end: 2, mode: .joined, directory: directory, name: "Clip", subtitle: imageSub) }
    }

    @Test func subtitleCutsApplyOffsetDriftAndScopedShifts() {
        var sync = SubtitleSync(offset: -1, rate: 2)
        sync.shiftFollowing(from: 2, by: -0.5)
        let subtitle = ClipExportSubtitle(file: source.media, stream: 3, codec: "ass", sync: sync)
        let cues = [SubtitleCue(id: 0, start: 0.5, end: 1.5, text: "Overlaps start"),
                    SubtitleCue(id: 1, start: 2, end: 3, text: "Overlaps end"),
                    SubtitleCue(id: 2, start: 4, end: 5, text: "Outside")]
        let clipped = Subtitles.parse(subtitle.clippedSRT(cues, start: 1, end: 4))
        #expect(clipped == [SubtitleCue(id: 0, start: 0, end: 1, text: "Overlaps start"),
                            SubtitleCue(id: 1, start: 1.5, end: 3, text: "Overlaps end")])
        #expect(subtitle.scanEnd(for: 4) > 2.75)
        #expect(Subtitles.parse(subtitle.clippedSRT(cues, start: 8, end: 9)).count == 1)
        #expect(Subtitles.parse(subtitle.clippedSRT(cues, start: 9, end: 10)).isEmpty)
    }

    private func tool(_ name: String) throws -> URL {
        URL(fileURLWithPath: try #require(["/opt/homebrew/bin/\(name)", "/usr/local/bin/\(name)", "/usr/bin/\(name)"].first(where: FileManager.default.isExecutableFile)))
    }
    private func run(_ executable: URL, _ args: [String]) throws -> Data {
        let process = Process(), pipe = Pipe()
        process.executableURL = executable; process.arguments = args
        process.standardOutput = pipe; process.standardError = FileHandle.nullDevice
        try process.run()
        let data = pipe.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        #expect(process.terminationStatus == 0)
        return data
    }
    private func export(_ request: ClipExportRequest, executable: URL? = nil, cancelled: Bool = false) async -> Result<[URL], Error> {
        let job = ClipExportJob(request: request, executable: executable)
        if cancelled { job.cancel() }
        return await withCheckedContinuation { continuation in
            job.start(progress: { _ in }, completion: { continuation.resume(returning: $0) })
        }
    }

    @Test(.enabled(if: ExternalTool.path("ffmpeg") != nil, "Clip export needs the ffmpeg Player bundles or finds with Homebrew"))
    func exportsAllModesWithAccurateCutsAndSelectedAudio() async throws {
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent("player-clip-tests-\(UUID().uuidString)")
        try fm.createDirectory(at: root, withIntermediateDirectories: false)
        defer { try? fm.removeItem(at: root) }
        let ffmpeg = try tool("ffmpeg"), ffprobe = try tool("ffprobe")
        let media = root.appendingPathComponent("source.mkv")
        let subtitleFile = root.appendingPathComponent("source.srt")
        let subtitleText = "1\n00:00:00,750 --> 00:00:02,000\nBoundary café\n\n2\n00:00:02,500 --> 00:00:03,500\nEnd boundary\n"
        try subtitleText.write(to: subtitleFile, atomically: true, encoding: .utf8)
        _ = try run(ffmpeg, ["-v", "error", "-f", "lavfi", "-i", "color=c=red:s=160x90:r=24:d=2",
                            "-f", "lavfi", "-i", "color=c=blue:s=160x90:r=24:d=2",
                            "-f", "lavfi", "-i", "sine=frequency=440:duration=4",
                            "-f", "lavfi", "-i", "sine=frequency=880:duration=4",
                            "-i", subtitleFile.path,
                            "-filter_complex", "[0:v][1:v]concat=n=2:v=1:a=0[v]", "-map", "[v]", "-map", "2:a", "-map", "3:a",
                            "-map", "4:s", "-c:s", "srt", "-c:v", "libx264", "-preset", "ultrafast", "-g", "96", "-c:a", "aac", media.path])
        let original = try Data(contentsOf: media)
        let source = ClipExportSource(media: media, duration: 4, videoStream: 0, audioStream: 2)
        for mode in ClipExportMode.allCases {
            let request = try ClipExportRequest(source: source, start: 1.25, end: 2.75, mode: mode, directory: root, name: mode.rawValue,
                                               subtitle: ClipExportSubtitle(file: media, stream: 3, codec: "subrip"))
            let outputs = try await export(request).get()
            #expect(outputs.count == (mode == .separate ? 3 : 2))
            for file in outputs {
                if file.pathExtension == "srt" {
                    let cues = Subtitles.parse(try String(contentsOf: file, encoding: .utf8))
                    #expect(cues.count == 2)
                    #expect(cues.first?.text == "Boundary café")
                    #expect(cues.first?.start == 0)
                    #expect(abs((cues.first?.end ?? -1) - 0.75) < 0.03)
                    #expect(abs((cues.last?.start ?? -1) - 1.25) < 0.03)
                    #expect(cues.last?.end == 1.5)
                    continue
                }
                let data = try run(ffprobe, ["-v", "error", "-show_entries", "stream=codec_type:format=duration", "-of", "json", file.path])
                let info = try #require(JSONSerialization.jsonObject(with: data) as? [String: Any])
                let streams = try #require(info["streams"] as? [[String: Any]])
                let types = Set(streams.compactMap { $0["codec_type"] as? String })
                let duration = try #require((info["format"] as? [String: Any])?["duration"] as? String)
                #expect(abs((Double(duration) ?? 0) - 1.5) < 0.1)
                let expected: Set<String> = mode == .joined ? ["video", "audio"] : file.pathExtension == "mp4" ? ["video"] : ["audio"]
                #expect(types == expected)
                if types.contains("video") {
                    for (time, channel) in [("0", 0), ("1.4", 2)] {
                        let pixel = try run(ffmpeg, ["-v", "error", "-ss", time, "-i", file.path, "-vf", "scale=1:1", "-frames:v", "1", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"])
                        #expect(pixel.count == 3)
                        #expect(pixel.count == 3 && pixel[channel] > 200)
                    }
                }
                if types.contains("audio") {
                    let pcm = try run(ffmpeg, ["-v", "error", "-i", file.path, "-map", "0:a:0", "-ac", "1", "-ar", "8000", "-f", "s16le", "pipe:1"])
                    let samples = stride(from: 0, to: pcm.count - 1, by: 2).map { Int16(bitPattern: UInt16(pcm[$0]) | UInt16(pcm[$0 + 1]) << 8) }
                    let crossings = zip(samples, samples.dropFirst()).filter { $0 < 0 && $1 >= 0 }.count
                    let frequency = Double(crossings) / (Double(samples.count) / 8000)
                    #expect(abs(frequency - 880) < 15, "Must export the selected second audio track")
                }
            }
        }
        // A repeated export uses a new folder and preserves existing outputs.
        let request = try ClipExportRequest(source: source, start: 1, end: 2, mode: .video, directory: root, name: "video")
        let existing = root.appendingPathComponent("video/video.mp4")
        let previous = try Data(contentsOf: existing)
        let repeated = try await export(request).get()
        #expect(repeated.count == 1)
        #expect(repeated[0].deletingLastPathComponent().lastPathComponent == "video (2)")
        #expect(try Data(contentsOf: existing) == previous)
        #expect(try Data(contentsOf: media) == original)
        // External legacy-encoded subtitles use their own saved timing.
        try #require(subtitleText.data(using: .windowsCP1252)).write(to: subtitleFile)
        let external = try ClipExportRequest(source: source, start: 1.25, end: 2.75, mode: .audio, directory: root, name: "subtitle-source",
                                              subtitle: ClipExportSubtitle(file: subtitleFile, stream: nil, codec: "srt", sync: SubtitleSync(offset: 0.5)))
        let externalFiles = try await export(external).get()
        #expect(externalFiles.count == 2)
        let externalCues = Subtitles.parse(try String(contentsOf: externalFiles[1], encoding: .utf8))
        #expect(externalCues == [SubtitleCue(id: 0, start: 0, end: 1.25, text: "Boundary café")])
        #expect(try fm.contentsOfDirectory(atPath: externalFiles[0].deletingLastPathComponent().path).count == 2)
        #expect(try fm.contentsOfDirectory(atPath: root.path).allSatisfy { !$0.hasPrefix(".player-clip-") })
    }

    @Test func failureAndCancellationLeaveNoPartialOutputs() async throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent("player-clip-failure-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: false)
        defer { try? FileManager.default.removeItem(at: root) }
        let request = try ClipExportRequest(source: source, start: 1, end: 2, mode: .separate, directory: root, name: "Clip")
        if case .success = await export(request, executable: URL(fileURLWithPath: "/usr/bin/false")) { Issue.record("Expected export failure") }
        if case .success = await export(request, cancelled: true) { Issue.record("Expected cancellation") }
        // Cancel a running child process, not just a queued job.
        let sleeper = root.appendingPathComponent("slow-export")
        try Data("#!/bin/sh\nexec /bin/sleep 30\n".utf8).write(to: sleeper)
        try FileManager.default.setAttributes([.posixPermissions: 0o700], ofItemAtPath: sleeper.path)
        let job = ClipExportJob(request: request, executable: sleeper)
        let result: Result<[URL], Error> = await withCheckedContinuation { continuation in
            job.start(progress: { _ in }, completion: { continuation.resume(returning: $0) })
            DispatchQueue.global().asyncAfter(deadline: .now() + 0.2) { job.cancel() }
        }
        if case .success = result { Issue.record("Expected running export cancellation") }
        try FileManager.default.removeItem(at: sleeper)
        #expect(try FileManager.default.contentsOfDirectory(atPath: root.path).isEmpty)
    }

    /// Cancelling stops a running ffmpeg at once, even one that ignores SIGTERM as children started
    /// from dispatch queues do on Linux, and leaves nothing behind.
    @Test func cancellingStopsARunningExportQuickly() async throws {
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent("player-clip-cancel-\(UUID().uuidString)")
        try fm.createDirectory(at: root, withIntermediateDirectories: false)
        defer { try? fm.removeItem(at: root) }
        let tools = fm.temporaryDirectory.appendingPathComponent("player-clip-tool-\(UUID().uuidString)")
        try fm.createDirectory(at: tools, withIntermediateDirectories: false)
        defer { try? fm.removeItem(at: tools) }
        let tool = tools.appendingPathComponent("ffmpeg")
        try Data("#!/bin/sh\n\(ChildProcessTests.ignoringTerm)echo out_time_us=500000; exec /bin/sleep 30\n".utf8).write(to: tool)
        try fm.setAttributes([.posixPermissions: 0o700], ofItemAtPath: tool.path)
        let request = try ClipExportRequest(source: source, start: 1, end: 2, mode: .separate, directory: root, name: "Clip")
        let job = ClipExportJob(request: request, executable: tool)
        // Both callbacks run on the export queue. Time only cancellation, excluding CI scheduling
        // delays before the child starts and after the awaiting test resumes.
        let (result, elapsed): (Result<[URL], Error>, Duration?) = await withCheckedContinuation { continuation in
            var cancelled: ContinuousClock.Instant?
            job.start(progress: { _ in
                cancelled = .now
                job.cancel()
            }, completion: { result in
                continuation.resume(returning: (result, cancelled?.duration(to: .now)))
            })
        }
        let latency = try #require(elapsed, "The encoder must report progress before cancellation")
        #expect(latency < .seconds(10))
        if case .failure(let error) = result { #expect(error.localizedDescription == "Export cancelled.") }
        else { Issue.record("Expected cancellation") }
        #expect(try fm.contentsOfDirectory(atPath: root.path).isEmpty)
    }

    @Test func aMissingFFmpegSaysHowToInstallIt() async throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent("player-clip-missing-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: false)
        defer { try? FileManager.default.removeItem(at: root) }
        let request = try ClipExportRequest(source: source, start: 1, end: 2, mode: .separate, directory: root, name: "Clip")
        let job = ClipExportJob(request: request, ffmpeg: { nil })
        let result: Result<[URL], Error> = await withCheckedContinuation { continuation in
            job.start(progress: { _ in }, completion: { continuation.resume(returning: $0) })
        }
        guard case .failure(let error) = result else { Issue.record("Expected a missing-ffmpeg failure"); return }
        #if os(Linux)
        #expect(error.localizedDescription == "FFmpeg is required to export clips. Install it with your package manager and try again.")
        #else
        #expect(error.localizedDescription == "FFmpeg is required to export clips. Install it with Homebrew and try again.")
        #endif
    }
}
