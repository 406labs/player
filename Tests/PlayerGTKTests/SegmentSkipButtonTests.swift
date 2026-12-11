import Foundation
import Testing
import PlayerCore
import PlayerEngine
import PlayerPresentation
@testable import PlayerGTK

extension LoadedPlayer {
    /// Detected segments without running fpcalc: the model's fixed segments stand in for the audio match.
    func force(intro: IntroInterval? = nil, outro: IntroInterval? = nil) {
        var segments: [EpisodeSegmentKind: IntroInterval] = [:]
        segments[.intro] = intro; segments[.outro] = outro
        model.smokeTestSegments = segments
        model.detectIntro(); model.detectOutro()
    }
}

struct SegmentSkipButtonTests {
    private let intro = IntroInterval(start: 70, end: 160)
    private let outro = IntroInterval(start: 1_300, end: 1_380)

    @Test func insideTheIntroTheButtonOffersToSkipItToItsEnd() throws {
        let player = try LoadedPlayer()
        player.force(intro: intro)
        player.model.seek(90)
        let text = try #require(SegmentSkipText.current(player.model))
        #expect(text.kind == .intro)
        #expect(text.title == "Skip Intro")
        #expect(text.tooltip == "Skip Intro (I)")
        #expect(text.dismiss == "Dismiss this intro")
        player.model.skipSegment(text.kind)
        #expect(player.model.position == 160)
        #expect(SegmentSkipText.current(player.model) == nil)
    }

    @Test func theLastTenthOfASecondOffersNothing() throws {
        let player = try LoadedPlayer()
        player.force(intro: intro)
        player.model.seek(159.85)
        #expect(SegmentSkipText.current(player.model)?.kind == .intro)
        player.model.seek(159.95)
        #expect(SegmentSkipText.current(player.model) == nil)
    }

    @Test func onlyTheSegmentUnderThePlayheadIsOffered() throws {
        let player = try LoadedPlayer()
        player.force(intro: intro, outro: outro)
        player.model.seek(100)
        #expect(SegmentSkipText.current(player.model)?.kind == .intro)
        player.model.seek(600)
        #expect(SegmentSkipText.current(player.model) == nil)
        player.model.seek(1_320)
        let text = try #require(SegmentSkipText.current(player.model))
        #expect(text.kind == .outro)
        #expect(text.title == "Skip Outro")
        #expect(text.tooltip == "Skip Outro (I)")
        #expect(text.dismiss == "Dismiss this outro")
    }

    @Test func dismissingTheOutroRemovesIt() throws {
        let player = try LoadedPlayer()
        player.force(outro: outro)
        player.model.seek(1_320)
        #expect(player.model.playbackOutro == outro)
        player.model.dismissSegment(.outro)
        #expect(player.model.playbackOutro == nil)
        #expect(player.model.outroDismissed)
        #expect(SegmentSkipText.current(player.model) == nil)
        // The dismissal is stored for the file, so detecting again keeps it.
        player.model.detectOutro()
        #expect(player.model.outroDismissed && player.model.playbackOutro == nil)
    }

    /// Automatic skipping has no switch on Linux, so playback runs through a detected intro untouched.
    @Test func playbackRunsThroughADetectedIntroWithoutSkipping() throws {
        let player = try LoadedPlayer(capabilities: LinuxEnvironment.capabilities)
        player.force(intro: intro)
        #expect(player.model.playbackIntro == intro)
        #expect(!player.model.paused)
        for time in stride(from: 60.0, through: 170, by: 5) {
            player.engine.numbers["time-pos"] = time
            player.scheduler.advance(by: 0.2)
            #expect(player.model.position == time)
        }
        #expect(!player.engine.commands.contains { $0.first == "seek" })
        #expect(player.model.indicator?.text != "Intro skipped")
    }

    @Test func detectionWithoutAResultLeavesNoSegmentAndNoNotice() throws {
        let tracks: [[String: Any]] = [
            ["id": 1, "type": "video", "selected": true, "codec": "h264", "ff-index": 0],
            ["id": 1, "type": "audio", "selected": true, "lang": "eng", "title": "English", "ff-index": 1]
        ]
        let player = try LoadedPlayer(capabilities: LinuxEnvironment.capabilities, tracks: tracks)
        // Opening the file started detection; the one-byte file cannot match anything.
        #expect(player.model.analyzingIntro)
        let deadline = Date().addingTimeInterval(30)
        // Wait for both analyses, so no result arrives after the test ends.
        while (player.model.analyzingIntro || player.model.analyzingOutro) && Date() < deadline {
            Thread.sleep(forTimeInterval: 0.02)
            player.scheduler.advance(by: 0)
        }
        #expect(!player.model.analyzingIntro && !player.model.analyzingOutro)
        #expect(player.model.playbackIntro == nil && player.model.playbackOutro == nil)
        #expect(player.model.notice == nil)
        #expect(SegmentSkipText.current(player.model) == nil)
    }
}
