import Foundation
import Testing
import PlayerCore
@testable import PlayerEngine

/// Runs scheduled work on a private serial queue. Unlike `ManualScheduler`, it accepts
/// `perform` from mpv's own threads, which a real engine needs.
private final class QueueScheduler: MainScheduler {
    let queue = DispatchQueue(label: "player.tests.engine")
    func perform(_ work: @escaping () -> Void) { queue.async(execute: work) }
    func schedule(after delay: TimeInterval, _ work: @escaping () -> Void) -> SchedulerToken {
        let item = DispatchWorkItem(block: work)
        queue.asyncAfter(deadline: .now() + delay, execute: item)
        return SchedulerToken { item.cancel() }
    }
    func repeating(every interval: TimeInterval, tolerance: TimeInterval, _ work: @escaping () -> Void) -> SchedulerToken {
        let timer = DispatchSource.makeTimerSource(queue: queue)
        timer.schedule(deadline: .now() + interval, repeating: interval)
        timer.setEventHandler(handler: work)
        timer.resume()
        return SchedulerToken { timer.cancel() }
    }
}

private func ffmpeg() -> String? {
    ["/usr/bin/ffmpeg", "/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg"].first(where: FileManager.default.isExecutableFile)
}

struct MPVEngineTests {
    @Test(.enabled(if: ffmpeg() != nil, "Needs ffmpeg to generate the test clip"))
    func loadsAClipAndReportsDurationAndTracks() async throws {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: directory) }
        let clip = directory.appendingPathComponent("clip.mkv")
        let generate = Process()
        generate.executableURL = URL(fileURLWithPath: try #require(ffmpeg()))
        generate.arguments = ["-nostdin", "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=320x240:rate=24:duration=3",
                              "-f", "lavfi", "-i", "sine=frequency=440:duration=3", "-c:v", "mpeg4", "-c:a", "aac", "-y", clip.path]
        try generate.run(); generate.waitUntilExit()
        try #require(generate.terminationStatus == 0)

        let scheduler = QueueScheduler()
        let engine = try MPVEngine(scheduler: scheduler)
        let loaded: (duration: Double?, tracks: [[String: Any]]) = await withCheckedContinuation { continuation in
            scheduler.queue.async {
                // No window renders in this test, so decode without a video output.
                engine.set("vo", "null")
                engine.set("ao", "null")
                engine.onFileLoaded = {
                    engine.onFileLoaded = nil
                    continuation.resume(returning: (engine.number("duration"), engine.tracks()))
                }
                engine.command(["loadfile", clip.path])
            }
        }
        let duration = try #require(loaded.duration)
        #expect(abs(duration - 3) < 0.2)
        let types = Set(loaded.tracks.compactMap { $0["type"] as? String })
        #expect(types == ["video", "audio"])
        scheduler.queue.sync { #expect(engine.path == clip.path) }
    }

    @Test func fakeEngineRecordsCommandsAndReplaysLoading() {
        let engine = FakePlaybackEngine()
        var loadedDuration: Double?
        engine.onFileLoaded = { loadedDuration = engine.number("duration") }
        engine.command(["loadfile", "/media/Episode 1.mkv"])
        engine.set("pause", "no")
        engine.finishLoading(duration: 1_400)
        #expect(engine.commands == [["loadfile", "/media/Episode 1.mkv"]])
        #expect(engine.path == "/media/Episode 1.mkv")
        #expect(!engine.playbackState.paused)
        #expect(loadedDuration == 1_400)
        #expect(engine.lastSet("pause") == "no")
    }
}
