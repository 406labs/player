import Foundation
import Testing
import PlayerCore
import PlayerEngine
@testable import PlayerGTK

@Suite(.serialized)
struct CoverArtTests {
    private let scheduler = ManualScheduler()
    private let engine = FakePlaybackEngine()
    private let directory = FileManager.default.temporaryDirectory.appendingPathComponent("covers-\(UUID().uuidString)")

    private func screenshots() -> [[String]] { engine.commands.filter { $0.first == "screenshot-to-file" } }

    @Test func aFileFromTheStartIsCapturedOnceAfterAFewSeconds() {
        let cover = CoverArt(engine: engine, scheduler: scheduler, directory: directory)
        let media = UUID()
        cover.follow(media: media, hasVideo: true, resumed: false)
        scheduler.advance(by: CoverArt.startDelay - 0.1)
        #expect(screenshots().isEmpty)
        scheduler.advance(by: 0.1)
        #expect(screenshots() == [["screenshot-to-file", directory.appendingPathComponent("\(media.uuidString).jpg").path, "video"]])
        cover.follow(media: media, hasVideo: true, resumed: false)
        scheduler.advance(by: 60)
        #expect(screenshots().count == 1)
    }

    @Test func aResumedFileIsCapturedSoonAndAudioIsNotCaptured() {
        let cover = CoverArt(engine: engine, scheduler: scheduler, directory: directory)
        cover.follow(media: UUID(), hasVideo: false, resumed: true)
        scheduler.advance(by: 60)
        #expect(screenshots().isEmpty)
        cover.follow(media: UUID(), hasVideo: true, resumed: true)
        scheduler.advance(by: CoverArt.resumedDelay)
        #expect(screenshots().count == 1)
    }

    @Test func aCapturedCoverIsPublishedUntilTheFileChanges() throws {
        let cover = CoverArt(engine: engine, scheduler: scheduler, directory: directory)
        var changes = 0
        cover.onChange = { changes += 1 }
        let media = UUID()
        // The fake engine writes nothing, so the test plays mpv's part.
        let file = directory.appendingPathComponent("\(media.uuidString).jpg")
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try Data([0xFF, 0xD8]).write(to: file)
        cover.follow(media: media, hasVideo: true, resumed: true)
        scheduler.advance(by: CoverArt.resumedDelay)
        #expect(cover.url == file)
        #expect(changes == 1)
        cover.follow(media: nil, hasVideo: false, resumed: false)
        #expect(cover.url == nil)
        #expect(changes == 2)
        #expect(!FileManager.default.fileExists(atPath: file.path))
    }

    private static let ffmpeg = ["/usr/bin/ffmpeg", "/usr/local/bin/ffmpeg"].first { FileManager.default.isExecutableFile(atPath: $0) }

    @Test(.enabled(if: ffmpeg != nil, "needs ffmpeg to make a video"))
    func whenThePlayingEngineCannotCaptureTheFrameIsDecodedFromTheFile() throws {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let video = directory.deletingLastPathComponent().appendingPathComponent("cover-source-\(UUID().uuidString).mkv")
        defer { try? FileManager.default.removeItem(at: video) }
        let encode = Process()
        encode.executableURL = URL(fileURLWithPath: Self.ffmpeg!)
        encode.arguments = ["-loglevel", "error", "-f", "lavfi", "-i", "testsrc=size=160x90:rate=10", "-t", "3", video.path]
        try encode.run(); encode.waitUntilExit()
        let cover = CoverArt(engine: engine, scheduler: scheduler, directory: directory)
        engine.commandResult = -1
        engine.path = video.path
        engine.numbers["time-pos"] = 2
        cover.follow(media: UUID(), hasVideo: true, resumed: true)
        scheduler.advance(by: CoverArt.resumedDelay)
        let deadline = Date().addingTimeInterval(15)
        while cover.url == nil && Date() < deadline { usleep(20_000); scheduler.advance(by: 0) }
        let url = try #require(cover.url)
        let bytes = try Data(contentsOf: url)
        #expect(bytes.prefix(2) == Data([0xFF, 0xD8]))
        #expect(try FileManager.default.contentsOfDirectory(atPath: directory.path) == [url.lastPathComponent])
    }

    @Test func aFailedScreenshotPublishesNoCover() {
        let cover = CoverArt(engine: engine, scheduler: scheduler, directory: directory)
        var changes = 0
        cover.onChange = { changes += 1 }
        engine.commandResult = -1
        cover.follow(media: UUID(), hasVideo: true, resumed: true)
        scheduler.advance(by: CoverArt.resumedDelay)
        #expect(screenshots().count == 1)
        #expect(cover.url == nil)
        #expect(changes == 0)
    }
}
