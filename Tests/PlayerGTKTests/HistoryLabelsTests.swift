import Foundation
import Testing
@testable import PlayerCore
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

    // MARK: - History cards and file rows

    private static let calendar: Calendar = {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "UTC")!
        return calendar
    }()
    private static let locale = Locale(identifier: "en_US")
    /// Noon, March 10, 2026, UTC.
    private let now = Date(timeIntervalSince1970: 1_773_144_000)

    private func entry(_ path: String, position: Double, duration: Double, bookmarks: Int? = nil,
                       lastPlayed: Date? = nil) -> PlaybackHistoryEntry {
        var entry = PlaybackHistoryEntry(id: UUID(), url: URL(fileURLWithPath: path), lastPlayed: lastPlayed ?? now,
                                         position: position, duration: duration)
        entry.bookmarkCount = bookmarks
        return entry
    }

    private func card(_ entry: PlaybackHistoryEntry) -> HistoryCardState {
        HistoryCardState(entry: entry, now: now, calendar: Self.calendar, locale: Self.locale)
    }

    private func row(_ url: URL, entry: PlaybackHistoryEntry? = nil, record: PlaybackRecord? = nil,
                     lastPlayed: PlaybackHistoryEntry) -> HistoryFileRowState {
        HistoryFileRowState(url: url, entry: entry, record: record, lastPlayed: lastPlayed,
                            now: now, calendar: Self.calendar, locale: Self.locale)
    }

    @Test func theHeadingCountsFilesAndMatchesWhileSearching() {
        #expect(HistoryLabels.heading(total: 12, matches: 12, searching: false) == "12 files")
        #expect(HistoryLabels.heading(total: 1, matches: 1, searching: false) == "1 file")
        #expect(HistoryLabels.heading(total: 12, matches: 3, searching: true) == "3 of 12 files")
    }

    @Test func aFolderPathWritesTheHomeFolderAsATilde() {
        #expect(HistoryLabels.abbreviated("/home/ana/Videos/Show", home: "/home/ana") == "~/Videos/Show")
        #expect(HistoryLabels.abbreviated("/home/ana", home: "/home/ana") == "~")
        #expect(HistoryLabels.abbreviated("/home/anabel/Show", home: "/home/ana") == "/home/anabel/Show")
        #expect(HistoryLabels.abbreviated("/media/disk/Show", home: "/home/ana") == "/media/disk/Show")
    }

    @Test func aDayReadsTodayYesterdayOrItsDate() {
        func title(_ date: Date) -> String {
            HistoryLabels.dayTitle(date, now: now, calendar: Self.calendar, locale: Self.locale)
        }
        #expect(title(now) == "Today")
        #expect(title(now.addingTimeInterval(-24 * 3_600)) == "Yesterday")
        #expect(title(now.addingTimeInterval(-7 * 24 * 3_600)) == "March 3, 2026")
    }

    @Test func aCardPartWayThroughReadsItsPercentAndContinues() {
        let state = card(entry("/videos/Show/Show - 03.mkv", position: 1_260, duration: 2_520, bookmarks: 2))
        #expect(state.completion == "50% watched")
        #expect(state.time == "21:00 / 42:00")
        #expect(state.fraction == 0.5)
        #expect(state.playLabel == "Continue Watching")
        #expect(state.playTooltip == "Resume Show - 03.mkv")
        #expect(state.bookmarkCount == 2)
        #expect(state.date == "Today")
        #expect(state.show == "Show")
        #expect(state.episode == "Show - 03")
    }

    @Test func aFinishedCardOffersTheNextFile() {
        let state = card(entry("/videos/Show/Show - 03.mkv", position: 2_520, duration: 2_520))
        #expect(state.completion == "Finished")
        #expect(state.playLabel == "Play Next File")
        #expect(state.playTooltip == "Play the file after Show - 03.mkv")
        #expect(state.bookmarkCount == 0)
    }

    @Test func aCardOfUnknownLengthShowsOnlyItsPosition() {
        let state = card(entry("/videos/Show/Show - 03.mkv", position: 90, duration: 0))
        #expect(state.time == "1:30")
        #expect(state.fraction == nil)
        #expect(state.completion == nil)
    }

    @Test func aFolderFileNeverPlayedReadsPlayWithNoProgress() {
        let last = entry("/videos/Show/Show - 03.mkv", position: 60, duration: 2_400)
        let state = row(URL(fileURLWithPath: "/videos/Show/Show - 07.mkv"), record: PlaybackRecord(), lastPlayed: last)
        #expect(state.action == "Play")
        #expect(state.status == nil)
        #expect(state.fraction == nil)
        #expect(state.icon == .unplayed)
        #expect(state.available)
        #expect(!state.latest)
        #expect(state.title == "Show - 07")
        #expect(state.accessibleLabel == "Play Show - 07")
    }

    @Test func aFinishedFolderFileOutsideHistoryReadsWatched() {
        let last = entry("/videos/Show/Show - 03.mkv", position: 60, duration: 2_400)
        let state = row(URL(fileURLWithPath: "/videos/Show/Show - 02.mkv"),
                        record: record(position: 2_400, duration: 2_400), lastPlayed: last)
        #expect(state.status == "Watched")
        #expect(state.action == "Play again")
        #expect(state.icon == .finished)
    }

    /// An empty file in a fresh folder, so the entry pointing at it is available.
    private func existingFile(_ name: String) throws -> URL {
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent("player-history-\(UUID().uuidString)/Show")
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let file = folder.appendingPathComponent(name)
        try Data([0]).write(to: file)
        return file
    }

    @Test func aSearchResultWithoutARecordTakesItsBookmarkCountFromHistory() throws {
        let file = try existingFile("Show - 04.mkv")
        defer { try? FileManager.default.removeItem(at: file.deletingLastPathComponent().deletingLastPathComponent()) }
        let match = entry(file.path, position: 600, duration: 2_400, bookmarks: 3)
        let state = row(match.url, entry: match, record: nil, lastPlayed: match)
        #expect(state.bookmarkCount == 3)
        #expect(state.bookmarkItems.isEmpty)
        #expect(state.status == "25%")
        #expect(state.latest)
    }

    @Test func aSearchResultOfUnknownLengthShowsItsPosition() throws {
        let file = try existingFile("Show - 05.mkv")
        defer { try? FileManager.default.removeItem(at: file.deletingLastPathComponent().deletingLastPathComponent()) }
        let match = entry(file.path, position: 90, duration: 0)
        let state = row(match.url, entry: match, record: nil, lastPlayed: match)
        #expect(state.status == "1:30")
        #expect(state.fraction == nil)
        #expect(state.action == "Continue")
        #expect(state.icon == .started)
    }

    @Test func aFileStartedShowsItsPercentAndContinues() throws {
        let file = try existingFile("Show - 03.mkv")
        defer { try? FileManager.default.removeItem(at: file.deletingLastPathComponent().deletingLastPathComponent()) }
        let last = entry(file.path, position: 600, duration: 2_400)
        let state = row(last.url, entry: last, record: record(position: 600, duration: 2_400), lastPlayed: last)
        #expect(state.status == "25%")
        #expect(state.fraction == 0.25)
        #expect(state.action == "Continue")
        #expect(state.icon == .started)
        #expect(state.latest)
        #expect(state.tooltip == "Continue · Show - 03.mkv")
    }

    @Test func aFinishedHistoryFileShowsTheDayItWasPlayed() throws {
        let file = try existingFile("Show - 02.mkv")
        defer { try? FileManager.default.removeItem(at: file.deletingLastPathComponent().deletingLastPathComponent()) }
        let finished = entry(file.path, position: 2_400, duration: 2_400,
                             lastPlayed: now.addingTimeInterval(-24 * 3_600))
        let last = entry("/videos/Show/Show - 03.mkv", position: 60, duration: 2_400)
        #expect(row(finished.url, entry: finished, lastPlayed: last).status == "Yesterday")
    }

    @Test func aHistoryEntryWhoseFileIsMissingIsUnavailable() {
        let missing = entry("/videos/Show/Gone - 09.mkv", position: 600, duration: 2_400)
        let rows = HistoryFolderFile.rows([], history: [missing])
        let state = row(rows[0].url, entry: rows[0].entry, record: rows[0].record, lastPlayed: missing)
        #expect(!state.available)
        #expect(state.status == "Unavailable")
        #expect(state.icon == .unavailable)
        #expect(state.fraction == nil)
        #expect(state.tooltip == "File unavailable · /videos/Show/Gone - 09.mkv")
    }

    @Test func aRowWithTwoBookmarksOffersThemInTimeOrder() {
        let last = entry("/videos/Show/Show - 03.mkv", position: 60, duration: 2_400)
        var saved = record(position: 60, duration: 2_400)
        saved.bookmarks = [Bookmark(time: 1_500, label: "Fight"), Bookmark(time: 90)]
        let state = row(last.url, entry: last, record: saved, lastPlayed: last)
        #expect(state.bookmarkCount == 2)
        #expect(state.bookmarkItems.map(\.time) == [90, 1_500])
        #expect(state.bookmarkItems.map(\.title) == ["1:30", "25:00  Fight"])
        #expect(HistoryLabels.bookmarks(2) == "2 bookmarks")
        #expect(HistoryLabels.bookmarks(1) == "1 bookmark")
    }

    @Test func clearingHistoryKeepsTheSavedPositionForTheNextOpen() throws {
        let player = try EpisodeFolderPlayer()
        player.model.open(player.episode(3))
        player.engine.finishLoading(duration: 2_400)
        player.model.seek(720, showFeedback: false)
        player.model.showHistory()
        #expect(!player.model.history.isEmpty)

        player.model.clearHistory()
        #expect(player.model.history.isEmpty)
        #expect(FileManager.default.fileExists(atPath: player.episode(3).path))

        player.model.open(player.episode(3))
        player.engine.finishLoading(duration: 2_400)
        #expect(player.model.position == 720)
    }
}
