import Foundation
import Testing
import PlayerCore
@testable import PlayerPresentation

/// Counts what a session announces.
private final class Announcements {
    private(set) var changes = 0
    private(set) var seeks = 0
    private var tokens: [SchedulerToken] = []

    init(_ session: NowPlayingSession) {
        tokens = [session.changed.subscribe { [unowned self] in changes += 1 },
                  session.seeked.subscribe { [unowned self] in seeks += 1 }]
    }
}

@Suite(.serialized)
struct NowPlayingSessionTests {
    @Test func withNothingLoadedTheSessionIsStoppedAndIgnoresCommands() throws {
        let harness = try Harness()
        let session = NowPlayingSession(model: harness.model)
        #expect(session.snapshot.state == .stopped)
        #expect(session.snapshot.title == nil)
        for command: NowPlayingSession.Command in [.play, .pause, .toggle, .previous, .next] {
            #expect(!session.can(command))
            #expect(session.perform(command) == .nothingLoaded)
        }
        session.seek(by: 30)
        session.setPosition(300)
        #expect(!harness.engine.commands.contains { $0.first == "seek" })
        #expect(harness.model.media == nil)
    }

    @Test func playResumesAPausedFileOnlyOnce() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"))
        let session = NowPlayingSession(model: harness.model)
        harness.model.togglePause()
        #expect(session.snapshot.state == .paused)
        #expect(session.perform(.play) == .done)
        #expect(!harness.model.paused)
        #expect(session.snapshot.state == .playing)
        let pauseSets = harness.engine.sets.filter { $0.key == "pause" }.count
        #expect(session.perform(.play) == .done)
        #expect(harness.engine.sets.filter { $0.key == "pause" }.count == pauseSets)
        #expect(!harness.model.paused)
    }

    @Test func toggleFlipsThePausedState() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"))
        let session = NowPlayingSession(model: harness.model)
        #expect(session.perform(.toggle) == .done)
        #expect(harness.model.paused)
        #expect(session.perform(.toggle) == .done)
        #expect(!harness.model.paused)
    }

    @Test func nextOpensTheFollowingFileInTheFolder() throws {
        let harness = try Harness()
        _ = try harness.media("Episode 1.mkv")
        let middle = try harness.media("Episode 2.mkv"), last = try harness.media("Episode 3.mkv")
        harness.play(middle)
        let session = NowPlayingSession(model: harness.model)
        #expect(session.snapshot.title == "Episode 2")
        #expect(session.snapshot.canPrevious && session.snapshot.canNext)
        #expect(session.can(.previous) && session.can(.next))
        #expect(session.perform(.next) == .done)
        harness.engine.finishLoading(duration: 1_400, tracks: Harness.tracks)
        #expect(harness.model.media == last)
        #expect(session.snapshot.title == "Episode 3")
    }

    @Test func nextOnTheLastFileIsUnavailableAndStaysPut() throws {
        let harness = try Harness()
        _ = try harness.media("Episode 1.mkv")
        let last = try harness.media("Episode 2.mkv")
        harness.play(last)
        let session = NowPlayingSession(model: harness.model)
        #expect(!session.can(.next) && !session.snapshot.canNext)
        #expect(session.can(.previous))
        #expect(session.perform(.next) == .noAdjacentFile)
        #expect(harness.model.media == last)
    }

    @Test func seekingByAnOffsetMovesPlaybackAndIsAnnounced() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"))
        let session = NowPlayingSession(model: harness.model)
        let announced = Announcements(session)
        harness.model.seek(600, showFeedback: false)
        harness.scheduler.advance(by: 0)
        let seeks = announced.seeks
        session.seek(by: 30)
        harness.scheduler.advance(by: 0)
        #expect(harness.model.position == 630)
        #expect(session.snapshot.position == 630)
        #expect(harness.engine.commands.last == ["seek", "630.0", "absolute+exact"])
        #expect(announced.seeks > seeks)
        session.seek(by: 10_000)
        #expect(harness.model.position == 1_400)
    }

    @Test func settingThePositionMovesPlaybackAndIsAnnounced() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"))
        let session = NowPlayingSession(model: harness.model)
        let announced = Announcements(session)
        session.setPosition(300)
        harness.scheduler.advance(by: 0)
        #expect(harness.model.position == 300)
        #expect(harness.engine.commands.last == ["seek", "300.0", "absolute+exact"])
        #expect(announced.seeks == 1)
    }

    @Test func volumeTracksTheModelInBothDirections() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"))
        let session = NowPlayingSession(model: harness.model)
        session.setVolume(0.5)
        #expect(harness.model.volume == 50)
        harness.model.volume = 20
        #expect(session.snapshot.volume == 0.2)
    }

    @Test func everyChangeInTheWindowIsAnnounced() throws {
        let harness = try Harness()
        _ = try harness.media("Episode 1.mkv")
        harness.play(try harness.media("Episode 0.mkv"))
        let session = NowPlayingSession(model: harness.model)
        let announced = Announcements(session)
        func expectAnnounced(_ change: () -> Void, sourceLocation: SourceLocation = #_sourceLocation) {
            let before = announced.changes
            change()
            harness.scheduler.advance(by: 0)
            #expect(announced.changes > before, sourceLocation: sourceLocation)
        }
        expectAnnounced { harness.model.togglePause() }
        expectAnnounced { harness.model.seek(120, showFeedback: false) }
        harness.model.togglePause()
        expectAnnounced { harness.model.volume = 30 }
        expectAnnounced {
            harness.model.navigateFolder(1)
            harness.engine.finishLoading(duration: 1_400, tracks: Harness.tracks)
        }
        #expect(!harness.model.paused)
        expectAnnounced { harness.engine.onEnd?(true, nil) }
        #expect(harness.model.paused)
    }
}
