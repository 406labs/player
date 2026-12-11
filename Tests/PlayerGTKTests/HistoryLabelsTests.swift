import Foundation
import Testing
import PlayerCore
import PlayerEngine
import PlayerPresentation
@testable import PlayerGTK

/// A model playing a file from a folder of four episodes, driven by a fake engine.
final class EpisodeFolderPlayer {
    let root = FileManager.default.temporaryDirectory.appendingPathComponent("player-episodes-\(UUID().uuidString)")
    let engine = FakePlaybackEngine()
    let model: PlayerModel
    let store: RecordStore

    init() throws {
        try FileManager.default.createDirectory(at: root.appendingPathComponent("Show"), withIntermediateDirectories: true)
        let defaults = UserDefaults(suiteName: root.appendingPathComponent("preferences").path)!
        let storage = StorageLocations(dataRoot: root.appendingPathComponent("data"),
                                       cacheRoot: root.appendingPathComponent("cache"),
                                       playbackAttribute: "user.player.tests")
        store = RecordStore(directory: storage.playbackRecords, attribute: storage.playbackAttribute)
        let environment = PlatformEnvironment(scheduler: ManualScheduler(), storage: storage, capabilities: .none)
        model = PlayerModel(environment: environment, settings: PlaybackPreferences(defaults: defaults), engine: engine)
        for number in 1...4 { try Data([0]).write(to: episode(number)) }
    }

    func episode(_ number: Int) -> URL {
        root.appendingPathComponent("Show/Show - 0\(number).mkv").standardizedFileURL
    }

    deinit { try? FileManager.default.removeItem(at: root) }
}

struct HistoryLabelsTests {
    private let episode = URL(fileURLWithPath: "/videos/Show/Show - 03.mkv")
    private let playing = URL(fileURLWithPath: "/videos/Show/Show - 04.mkv")

    private func record(position: Double, duration: Double) -> PlaybackRecord {
        var record = PlaybackRecord()
        record.position = position
        record.duration = duration
        return record
    }

    @Test func aFinishedRecordReadsWatched() {
        let row = EpisodeRowState(url: episode, playing: playing, record: record(position: 2_400, duration: 2_400))
        #expect(row.status == "Watched")
        #expect(row.detail == "Watched")
        #expect(row.finished)
        #expect(row.percent == 100)
        #expect(row.icon == .watched)
        #expect(row.title == "Show - 03")
    }

    @Test func aRecordPartWayThroughShowsItsPositionAndDuration() {
        let row = EpisodeRowState(url: episode, playing: playing, record: record(position: 720, duration: 2_400))
        #expect(row.status == "12:00 / 40:00")
        #expect(row.percent == 30)
        #expect(!row.finished)
        #expect(row.icon == .unwatched)
    }

    @Test func anEpisodeWithoutARecordShowsNoProgress() {
        let row = EpisodeRowState(url: episode, playing: playing, record: nil)
        #expect(row.status == "Not started")
        #expect(row.percent == 0)
        #expect(!row.finished)
        #expect(!row.current)
    }

    @Test func thePlayingRowUsesTheLivePositionOverItsSavedRecord() {
        let row = EpisodeRowState(url: playing, playing: playing, record: record(position: 60, duration: 2_400),
                                  live: (position: 1_200, duration: 2_400), paused: false)
        #expect(row.current)
        #expect(row.status == "20:00 / 40:00")
        #expect(row.detail == "Current · 20:00 / 40:00")
        #expect(row.percent == 50)
        #expect(row.icon == .playing)
        let paused = EpisodeRowState(url: playing, playing: playing, record: nil,
                                     live: (position: 1_200, duration: 2_400), paused: true)
        #expect(paused.icon == .paused)
    }

    @Test func thePlayingRowKeepsItsRecordUntilTheFileLoads() {
        let row = EpisodeRowState(url: playing, playing: playing, record: record(position: 60, duration: 2_400),
                                  live: nil, paused: false)
        #expect(row.status == "1:00 / 40:00")
    }

    @Test func liveProgressOnlyAppliesToThePlayingRow() {
        let row = EpisodeRowState(url: episode, playing: playing, record: nil,
                                  live: (position: 1_200, duration: 2_400), paused: false)
        #expect(row.status == "Not started")
        #expect(!row.current)
    }

    @Test func theFooterCountsFiles() {
        #expect(HistoryLabels.fileCount(1) == "1 file")
        #expect(HistoryLabels.fileCount(10) == "10 files")
        #expect(HistoryLabels.fileCount(0) == "0 files")
    }

    @Test func aSearchMatchingNoFileSaysSo() throws {
        let player = try EpisodeFolderPlayer()
        player.model.open(player.episode(1))
        let matches = player.model.episodes(matching: "finale")
        #expect(matches.isEmpty)
        #expect(HistoryLabels.episodeListMessage(for: matches) == "No matching episodes")
        #expect(HistoryLabels.episodeListMessage(for: player.model.episodes(matching: "03")) == nil)
    }

    @Test func openingAFinishedEpisodeStartsOverAndTheCurrentOneKeepsItsPlace() throws {
        let player = try EpisodeFolderPlayer()
        try player.store.save(record(position: 2_400, duration: 2_400), for: player.episode(2))
        player.model.open(player.episode(4))
        player.engine.finishLoading(duration: 2_400)
        player.model.seek(720, showFeedback: false)
        let loads = player.engine.commands.filter { $0.first == "loadfile" }.count

        player.model.openEpisode(player.episode(4))
        #expect(player.model.media == player.episode(4))
        #expect(player.model.position == 720)
        #expect(player.engine.commands.filter { $0.first == "loadfile" }.count == loads)

        player.model.openEpisode(player.episode(2))
        let seeksBefore = player.engine.commands.filter { $0.first == "seek" }.count
        player.engine.finishLoading(duration: 2_400)
        #expect(player.model.media == player.episode(2))
        #expect(player.model.position == 0)
        #expect(player.engine.commands.filter { $0.first == "seek" }.count == seeksBefore)
    }
}
