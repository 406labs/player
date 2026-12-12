import Foundation
import Testing
import Observation
import PlayerCore
import PlayerEngine
@testable import PlayerPresentation

/// A player model wired to a fake engine, a manual clock and a private folder.
final class Harness {
    let root: URL
    let scheduler = ManualScheduler()
    let engine = FakePlaybackEngine()
    let settings: PlaybackPreferences
    let environment: PlatformEnvironment
    let model: PlayerModel
    let inhibitor = RecordingInhibitor()

    init(capabilities: PlatformCapabilities = .none, playbackAttribute: String = "user.player.tests",
         softwareRendering: Bool = false) throws {
        root = FileManager.default.temporaryDirectory.appendingPathComponent("player-model-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        // Named by a path, the settings are stored inside `root` rather than in ~/Library/Preferences.
        settings = PlaybackPreferences(defaults: UserDefaults(suiteName: root.appendingPathComponent("preferences").path)!)
        environment = PlatformEnvironment(scheduler: scheduler,
                                          storage: StorageLocations(dataRoot: root.appendingPathComponent("data"),
                                                                    cacheRoot: root.appendingPathComponent("cache"),
                                                                    playbackAttribute: playbackAttribute),
                                          capabilities: capabilities, displaySleep: inhibitor,
                                          softwareRendering: softwareRendering)
        model = PlayerModel(environment: environment, settings: settings, engine: engine)
    }

    deinit { try? FileManager.default.removeItem(at: root) }

    func media(_ name: String, in folder: String = "Show") throws -> URL {
        let directory = root.appendingPathComponent(folder, isDirectory: true)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let file = directory.appendingPathComponent(name)
        try Data([0]).write(to: file)
        return file.standardizedFileURL
    }

    static let tracks: [[String: Any]] = [
        ["id": 1, "type": "video", "selected": true, "codec": "h264", "ff-index": 0],
        ["id": 1, "type": "audio", "selected": true, "lang": "eng", "title": "English", "ff-index": 1],
        ["id": 2, "type": "audio", "selected": false, "lang": "spa", "title": "Spanish", "ff-index": 2],
        ["id": 1, "type": "sub", "selected": false, "lang": "eng", "title": "English", "codec": "subrip", "ff-index": 3]
    ]

    /// Opens `url` and plays mpv's part of loading it.
    func play(_ url: URL, duration: Double = 1_400) {
        model.open(url)
        engine.finishLoading(duration: duration, tracks: Self.tracks)
    }
}

final class RecordingInhibitor: DisplaySleepInhibitor {
    private(set) var states: [Bool] = []
    func setInhibited(_ inhibited: Bool) { states.append(inhibited) }
}

@Suite(.serialized)
struct PlayerModelTests {
    @Test func openingAFileLoadsItAndPublishesItsState() throws {
        let harness = try Harness()
        let file = try harness.media("Episode 1.mkv")
        harness.play(file)
        #expect(harness.engine.commands.contains(["loadfile", file.path]))
        #expect(harness.model.loaded)
        #expect(harness.model.duration == 1_400)
        #expect(harness.model.audioTracks.count == 2)
        #expect(harness.model.subtitleTracks.count == 1)
        #expect(harness.engine.lastSet("pause") == "no")
    }

    @Test func savedProgressResumesAndNewProgressIsSaved() throws {
        let harness = try Harness()
        let file = try harness.media("Episode 1.mkv")
        var record = PlaybackRecord(); record.position = 750; record.duration = 1_400
        try RecordStore(directory: harness.environment.storage.playbackRecords,
                        attribute: harness.environment.storage.playbackAttribute).save(record, for: file)
        harness.play(file)
        #expect(harness.engine.commands.contains(["seek", "750.0", "absolute+exact"]))

        harness.engine.numbers["time-pos"] = 900
        harness.scheduler.advance(by: 0.2)
        harness.model.save()
        let saved = RecordStore(directory: harness.environment.storage.playbackRecords,
                                attribute: harness.environment.storage.playbackAttribute).load(for: file)
        #expect(saved.position == 900)
    }

    @Test func pausingStopsSamplingAndResumingRestartsIt() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"))
        harness.scheduler.advance(by: 0.6)
        let playingReads = harness.engine.readCounts["time-pos", default: 0]
        #expect(playingReads >= 3)
        harness.model.togglePause()
        #expect(!harness.model.isSamplingPlayback)
        harness.scheduler.advance(by: 1)
        let pausedReads = harness.engine.readCounts["time-pos", default: 0]
        harness.scheduler.advance(by: 1)
        #expect(harness.engine.readCounts["time-pos", default: 0] == pausedReads)
        harness.model.togglePause()
        harness.scheduler.advance(by: 0.4)
        #expect(harness.engine.readCounts["time-pos", default: 0] > pausedReads)
    }

    @Test func choosingTracksSendsTheirIDsWithoutStartingDetection() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"))
        harness.model.chooseSubtitle(0)
        #expect(harness.engine.lastSet("sid") == "no")
        harness.model.chooseSubtitle(1)
        #expect(harness.engine.lastSet("sid") == "1")
        harness.model.chooseAudio(2)
        #expect(harness.engine.lastSet("aid") == "2")
        #expect(!harness.model.analyzingIntro)
    }

    @Test func historyGroupsAFolderAndContinueWatchingOpensTheLastFile() throws {
        let harness = try Harness()
        let first = try harness.media("Episode 1.mkv"), second = try harness.media("Episode 2.mkv")
        let model = PlayerModel(environment: harness.environment, settings: harness.settings, engine: harness.engine)
        model.open(first); harness.engine.finishLoading(duration: 1_400, tracks: Harness.tracks)
        model.open(second); harness.engine.finishLoading(duration: 1_400, tracks: Harness.tracks)
        let folders = PlaybackHistoryFolder.groups(in: model.history, query: "")
        #expect(folders.count == 1)
        #expect(folders.first?.lastPlayed.url == second)
        model.showHistory()
        #expect(model.media == nil)
        let continued = try #require(PlaybackHistoryFolder.groups(in: model.history, query: "").first)
        model.continueWatching(continued)
        #expect(model.media == second)
    }

    @Test func showingHistorySavesPositionAndResetsTheSession() throws {
        let harness = try Harness()
        let file = try harness.media("Episode 1.mkv")
        harness.play(file)
        harness.engine.numbers["time-pos"] = 600
        harness.model.showHistory()
        #expect(harness.model.media == nil)
        #expect(!harness.model.loaded)
        #expect(harness.engine.commands.last == ["stop"])
        let saved = RecordStore(directory: harness.environment.storage.playbackRecords,
                                attribute: harness.environment.storage.playbackAttribute).load(for: file)
        #expect(saved.position == 600)
    }

    @Test func aFileTheEngineRejectsLeavesTheModelUnloaded() throws {
        let harness = try Harness()
        harness.model.open(try harness.media("Broken.mkv"))
        harness.engine.onEnd?(false, "unrecognized file format")
        #expect(!harness.model.loaded)
        #expect(harness.model.notice?.contains("unrecognized file format") == true)
        #expect(harness.model.history.isEmpty)
    }

    @Test func subtitleStylingIsSkippedWithoutTheCapability() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"))
        #expect(harness.engine.lastSet("sub-outline-size") == nil)
        #expect(harness.engine.lastSet("sub-border-style") == nil)
        #expect(harness.engine.lastSet("sub-font-size") != nil)

        let styled = try Harness(capabilities: .all)
        styled.play(try styled.media("Episode 1.mkv"))
        #expect(styled.engine.lastSet("sub-outline-size") != nil)
    }

    @Test func displayStaysAwakeOnlyWhileVideoPlays() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"))
        #expect(harness.model.isPlayingVideo)
        #expect(harness.inhibitor.states.last == true)
        harness.model.togglePause()
        #expect(harness.inhibitor.states.last == false)
        harness.model.togglePause()
        #expect(harness.inhibitor.states.last == true)
        harness.model.showHistory()
        #expect(harness.inhibitor.states.last == false)
        #expect(harness.inhibitor.states == [true, false, true, false])
    }

    @Test func audioOnlyPlaybackLetsTheDisplaySleep() throws {
        let harness = try Harness()
        harness.model.open(try harness.media("Song.m4a"))
        harness.engine.finishLoading(duration: 200, tracks: [["id": 1, "type": "audio", "selected": true, "ff-index": 0]])
        #expect(!harness.model.isPlayingVideo)
        #expect(harness.inhibitor.states.isEmpty)
    }

    @Test func everyModelSharingSettingsAppliesAQualityChange() throws {
        let harness = try Harness()
        var second: PlayerModel? = PlayerModel(environment: harness.environment, settings: harness.settings,
                                               engine: FakePlaybackEngine())
        second = nil
        harness.settings.videoRenderingQuality = .highQuality
        #expect(harness.engine.renderingQuality == .highQuality)
        _ = second
    }

    /// Mesa's llvmpipe corrupts the picture with the High Quality options, so it always gets Efficient,
    /// while the stored choice stays for machines with a real GPU.
    @Test func softwareRenderingUsesEfficientWithoutChangingTheStoredChoice() throws {
        let harness = try Harness(softwareRendering: true)
        #expect(harness.engine.renderingQuality == .efficient)
        harness.settings.videoRenderingQuality = .highQuality
        #expect(harness.engine.renderingQuality == .efficient)
        harness.settings.videoRenderingQuality = .automatic
        #expect(harness.engine.renderingQuality == .efficient)
        #expect(harness.settings.videoRenderingQuality == .automatic)
        let stored = UserDefaults(suiteName: harness.root.appendingPathComponent("preferences").path)!
        #expect(PlaybackPreferences(defaults: stored).videoRenderingQuality == .automatic)
    }

    /// The name Linux stores playback records under; the Mac uses `com.406labs.player.playback`.
    static let linuxAttribute = "user.406labs.player.playback"

    @Test func bookmarksPersistAcrossSessionsOnLinux() throws {
        let harness = try Harness(playbackAttribute: Self.linuxAttribute)
        let file = try harness.media("Episode 1.mkv")
        harness.play(file)
        harness.model.addBookmark(at: 750, label: "Twist")
        harness.model.showHistory()

        let reopened = PlayerModel(environment: harness.environment, settings: harness.settings, engine: harness.engine)
        reopened.open(file); harness.engine.finishLoading(duration: 1_400, tracks: Harness.tracks)
        #expect(reopened.bookmarkList.items == [Bookmark(time: 750, label: "Twist")])
    }

    @Test func bookmarksSavedUnderAnotherPlatformsNameDoNotAppearOnLinux() throws {
        let harness = try Harness(playbackAttribute: Self.linuxAttribute)
        let file = try harness.media("Episode 1.mkv")
        var record = PlaybackRecord(); record.duration = 1_400; record.bookmarks = [Bookmark(time: 750)]
        // Linux only accepts `user.` names, so stand in for the other platform's record with another one.
        #expect(ExtendedAttributes.write(try JSONEncoder().encode(record), named: "user.player.tests.other", at: file.path))
        harness.play(file)
        #expect(harness.model.bookmarkList.isEmpty)
    }

    @Test func commandAvailabilityFollowsWhatIsLoaded() throws {
        let harness = try Harness()
        let model = harness.model
        #expect(!model.canBookmark && !model.canJumpToTime && !model.hasChapters && !model.canRestoreBookmarks)

        // Before the duration is known nothing can be bookmarked or jumped to.
        harness.play(try harness.media("Live.mkv"), duration: 0)
        #expect(model.loaded)
        #expect(!model.canBookmark && !model.canJumpToTime)

        harness.play(try harness.media("Episode 1.mkv"))
        #expect(model.canBookmark && model.canJumpToTime)
        #expect(!model.hasChapters)
        #expect(!model.canRestoreBookmarks)
        model.addBookmark(at: 100)
        model.removeAllBookmarks()
        #expect(model.canRestoreBookmarks)
        model.restoreRemovedBookmarks()
        #expect(!model.canRestoreBookmarks)

        harness.engine.lists["chapter-list"] = [["time": 0.0, "title": "Opening"], ["time": 90.0, "title": "Part A"]]
        harness.play(try harness.media("Episode 2.mkv"))
        #expect(model.hasChapters)
    }

    @Test func observedPropertyListCoversEveryObservedStoredProperty() throws {
        let harness = try Harness()
        // @Observable stores each observed property as `_name`; ignored ones keep their name.
        let stored = Set(Mirror(reflecting: harness.model).children.compactMap { $0.label }
            .filter { $0.hasPrefix("_") && !$0.hasPrefix("_$") }.map { String($0.dropFirst()) })
        let listed = PlayerModel.observedProperties.map(\.name)
        #expect(Set(listed).count == listed.count)
        #expect(stored.subtracting(listed).sorted() == [], "Add new observed properties to PlayerModel.observedProperties")
        #expect(Set(listed).subtracting(stored).sorted() == [])
    }

    @Test func clockTicksDoNotChangeAnyObservedModelState() throws {
        let harness = try Harness()
        harness.play(try harness.media("Show.S01E01.mkv"))
        harness.scheduler.advance(by: 1)
        var changes = 0
        withObservationTracking { harness.model.readObservedState() } onChange: { changes += 1 }
        harness.model.position = 1; harness.model.position = 2; harness.model.position = 3
        #expect(changes == 0)
        // The probe does see ordinary model changes.
        harness.model.notice = "Changed"
        #expect(changes == 1)
    }
}
