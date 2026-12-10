import Foundation
import Testing
import PlayerCore
import PlayerEngine
import PlayerPresentation
@testable import PlayerGTK

/// A player model on a fake engine with its own folder, driven by `scheduler`.
final class ModelHarness {
    let root: URL
    let engine = FakePlaybackEngine()
    let model: PlayerModel

    init(scheduler: MainScheduler = ManualScheduler()) throws {
        root = FileManager.default.temporaryDirectory.appendingPathComponent("player-gtk-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        let settings = PlaybackPreferences(defaults: UserDefaults(suiteName: root.appendingPathComponent("preferences").path)!)
        let environment = PlatformEnvironment(scheduler: scheduler,
                                              storage: StorageLocations(dataRoot: root.appendingPathComponent("data"),
                                                                        cacheRoot: root.appendingPathComponent("cache"),
                                                                        playbackAttribute: "user.player.tests"),
                                              capabilities: .none)
        model = PlayerModel(environment: environment, settings: settings, engine: engine)
    }

    deinit { try? FileManager.default.removeItem(at: root) }

    /// Creates `name` in a shared folder, opens it and plays mpv's part of loading it.
    @discardableResult
    func play(_ name: String, duration: Double = 1_400) throws -> URL {
        let folder = root.appendingPathComponent("Show", isDirectory: true)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let file = folder.appendingPathComponent(name)
        try Data([0]).write(to: file)
        model.open(file)
        engine.finishLoading(duration: duration, tracks: [["id": 1, "type": "video", "selected": true, "ff-index": 0]])
        return file
    }

    var state: MPRISState {
        MPRISState(snapshot: NowPlayingSession(model: model).snapshot, media: model.mediaSession, artURL: nil)
    }
}

@Suite(.serialized)
struct MPRISStateTests {
    @Test func withNothingLoadedPlayerIsStoppedAndUncontrollable() throws {
        let state = try ModelHarness().state
        #expect(state.properties["PlaybackStatus"] == .string("Stopped"))
        for property in ["CanPlay", "CanPause", "CanSeek", "CanGoNext", "CanGoPrevious"] {
            #expect(state.properties[property] == .bool(false), "\(property)")
        }
        #expect(state.properties["CanControl"] == .bool(true))
        #expect(state.properties["Metadata"] == .dictionary(["mpris:trackid": .objectPath(MPRISState.noTrack)]))
    }

    @Test func aPausedFilePublishesItsTitleLengthAndState() throws {
        let harness = try ModelHarness()
        try harness.play("Show 01.mkv", duration: 1_400)
        harness.model.togglePause()
        let state = harness.state
        #expect(state.properties["PlaybackStatus"] == .string("Paused"))
        guard case .dictionary(let metadata)? = state.properties["Metadata"] else { Issue.record("no metadata"); return }
        #expect(metadata["xesam:title"] == .string("Show 01"))
        #expect(metadata["mpris:length"] == .int64(1_400_000_000))
        #expect(metadata["mpris:trackid"] == .objectPath(state.trackID))
        #expect(metadata["mpris:artUrl"] == nil)
        #expect(state.properties["CanPlay"] == .bool(true))
        #expect(state.properties["CanSeek"] == .bool(true))
    }

    @Test func aCapturedCoverIsPublishedAsAFileURL() throws {
        let harness = try ModelHarness()
        try harness.play("Show 01.mkv")
        let cover = URL(fileURLWithPath: "/tmp/Covers/a b.jpg")
        let state = MPRISState(snapshot: NowPlayingSession(model: harness.model).snapshot,
                               media: harness.model.mediaSession, artURL: cover)
        guard case .dictionary(let metadata)? = state.properties["Metadata"] else { Issue.record("no metadata"); return }
        #expect(metadata["mpris:artUrl"] == .string("file:///tmp/Covers/a%20b.jpg"))
    }

    @Test func volumeIsPublishedAsAFraction() throws {
        let harness = try ModelHarness()
        harness.model.volume = 80
        #expect(harness.state.properties["Volume"] == .double(0.8))
    }

    @Test func pausingChangesOnlyThePlaybackStatus() throws {
        let harness = try ModelHarness()
        try harness.play("Show 01.mkv")
        let playing = harness.state
        harness.model.togglePause()
        #expect(harness.state.changes(since: playing) == ["PlaybackStatus": .string("Paused")])
        #expect(harness.state.changes(since: harness.state).isEmpty)
    }

    @Test func adjacentFilesDecideWhetherPreviousAndNextAreAvailable() throws {
        let harness = try ModelHarness()
        try harness.play("Show 01.mkv")
        try harness.play("Show 02.mkv")
        #expect(harness.state.properties["CanGoPrevious"] == .bool(true))
        #expect(harness.state.properties["CanGoNext"] == .bool(false))
    }

    @Test func eachOpenGetsANewTrackAndStalePositionsAreIgnored() throws {
        let harness = try ModelHarness()
        try harness.play("Show 01.mkv")
        let first = harness.state
        try harness.play("Show 02.mkv")
        let second = harness.state
        #expect(first.trackID != second.trackID)
        #expect(first.trackID.hasPrefix("/app/player/Player/Track/"))
        #expect(second.position(for: first.trackID, at: 300_000_000) == nil)
        #expect(second.position(for: second.trackID, at: 300_000_000) == 300)
        #expect(second.position(for: second.trackID, at: -1) == nil)
        #expect(second.position(for: second.trackID, at: 1_500_000_000) == nil)
    }
}
