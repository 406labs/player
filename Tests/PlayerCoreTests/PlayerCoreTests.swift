import Testing
import Foundation
@testable import PlayerCore

struct SubtitleTests {
    @Test func srtBOMCRLFAndMultiline() {
        let source = "\u{feff}1\r\n00:00:01,250 --> 00:00:03,500\r\nFirst line\r\nSecond line\r\n\r\n2\r\n00:01:00,000 --> 00:01:02,000\r\nNext"
        let cues = Subtitles.parse(source)
        #expect(cues.count == 2)
        #expect(cues[0].start == 1.25)
        #expect(cues[0].text == "First line\nSecond line")
        #expect(cues[1].end == 62)
    }
    @Test func webVTTSettingsAndCueIdentifiers() {
        let cues = Subtitles.parse("WEBVTT\n\nopening\n00:01.250 --> 00:03.500 align:start position:0%\nHello\n\n00:04.000 --> 00:05.000\nWorld")
        #expect(cues.count == 2)
        #expect(cues[0].start == 1.25)
    }
    @Test func malformedCuesAreIgnored() {
        #expect(Subtitles.parse("1\n00:05,000 --> 00:01,000\nBackwards\n\n2\nxx --> xx\nBroken").isEmpty)
        #expect(Subtitles.parse("1\nxx:01:02 --> 00:01:10\nBroken hour").isEmpty)
    }
    @Test func onePointOffsetDirection() {
        let sync = SubtitleSync.matching(subtitle: 12, video: 10)
        #expect(sync.offset == -2)
        #expect(sync.videoTime(for: 20) == 18)
    }
    @Test func twoPointDriftCorrection() throws {
        let sync = try #require(SubtitleSync.matching(firstSubtitle: 10, firstVideo: 12, secondSubtitle: 110, secondVideo: 117))
        #expect(abs(sync.rate - 1.05) < 0.000001)
        #expect(abs(sync.videoTime(for: 10) - 12) < 0.000001)
        #expect(abs(sync.videoTime(for: 110) - 117) < 0.000001)
        #expect(SubtitleSync.matching(firstSubtitle: 10, firstVideo: 12, secondSubtitle: 10, secondVideo: 20) == nil)
        #expect(SubtitleSync.matching(firstSubtitle: 10, firstVideo: 12, secondSubtitle: 110, secondVideo: 1) == nil)
    }
    @Test func exportDropsNegativeCuesClipsOverlapAndRenumbers() {
        let cues = [SubtitleCue(id: 0, start: 0, end: 1, text: "Gone"),
                    SubtitleCue(id: 1, start: 1, end: 3, text: "Clipped"),
                    SubtitleCue(id: 2, start: 60, end: 62, text: "Later")]
        let output = Subtitles.exportSRT(cues, sync: SubtitleSync(offset: -2))
        #expect(output == "1\n00:00:00,000 --> 00:00:01,000\nClipped\n\n2\n00:00:58,000 --> 00:01:00,000\nLater\n")
        #expect(Subtitles.parse(output).count == 2)
    }
    @Test func exportBakesInDrift() {
        let output = Subtitles.exportSRT([SubtitleCue(id: 0, start: 10, end: 12, text: "Hello")], sync: SubtitleSync(offset: 2, rate: 1.1))
        #expect(output.contains("00:00:13,000 --> 00:00:15,200"))
    }
}

struct PlaybackTests {
    #if os(macOS)
    @Test func lastSeenMovesAndPreservesRawColoredTags() throws {
        let temp = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: temp) }
        try FileManager.default.createDirectory(at: temp, withIntermediateDirectories: true)
        let first = temp.appendingPathComponent("01.mkv"), second = temp.appendingPathComponent("02.mkv")
        try Data().write(to: first); try Data().write(to: second)
        try FinderTags.write(["favorite\n6", "last-seen\n4"], to: first)
        try FinderTags.write(["downloaded\n2"], to: second)
        try FinderTags.markLastSeen(second)
        #expect(try FinderTags.read(first) == ["favorite\n6"])
        #expect(try FinderTags.read(second) == ["downloaded\n2", "last-seen\n4"])
        try FinderTags.markLastSeen(second)
        #expect(try FinderTags.read(second) == ["downloaded\n2", "last-seen\n4"])
    }
    #endif
    @Test func progressDoesNotOverwriteOnAccidentalOpen() {
        #expect(WatchProgress.percent(position: 0, duration: 100) == nil)
        #expect(WatchProgress.percent(position: 0.5, duration: 100) == nil)
        #expect(WatchProgress.percent(position: .nan, duration: 100) == nil)
        #expect(WatchProgress.percent(position: 10, duration: 0) == nil)
        #expect(WatchProgress.percent(position: 47.9, duration: 100) == 47)
        #expect(WatchProgress.percent(position: 96, duration: 100) == 100)
    }
    @Test func commentsPreserveUserNotesAndRemoveLegacyProgress() {
        #expect(WatchProgress.merging(comment: "12%\nMy note\nBudget: 90%\nlast-seen: 20% (1 / 5)", percent: 47) == "47%\nMy note\nBudget: 90%")
        #expect(WatchProgress.merging(comment: "", percent: 1) == "1%")
    }
    @Test func resumeRestartsCompletedMedia() {
        var record = PlaybackRecord(); record.position = 96; record.duration = 100
        #expect(record.resumePosition == 0)
        record.position = 45
        #expect(record.resumePosition == 45)
    }
    @Test func recordRoundTripRenameAndAttributeFallback() throws {
        let temp = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: temp) }
        try FileManager.default.createDirectory(at: temp, withIntermediateDirectories: true)
        let media = temp.appendingPathComponent("Episode.mkv")
        try Data("fixture".utf8).write(to: media)
        let store = RecordStore(directory: temp.appendingPathComponent("records"))
        var record = PlaybackRecord(); record.position = 42; record.duration = 100
        record.syncByTrack["English"] = SubtitleSync(offset: -1.25, rate: 1.001)
        record.audioKey = "Audio English"
        record.audioDelayByTrack = ["Audio English": 0.2, "Audio Spanish": -0.1]
        #expect(try store.save(record, for: media))
        #expect(store.load(for: media) == record)
        let moved = temp.appendingPathComponent("Renamed.mkv")
        try FileManager.default.moveItem(at: media, to: moved)
        #expect(store.load(for: moved) == record)
        let freshStore = RecordStore(directory: temp.appendingPathComponent("fresh-records"))
        #expect(freshStore.load(for: moved) == record)
    }
    @Test func corruptDataDoesNotCrashOrLoadInvalidTiming() throws {
        let temp = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: temp) }
        try FileManager.default.createDirectory(at: temp, withIntermediateDirectories: true)
        let media = temp.appendingPathComponent("Episode.mkv")
        try Data().write(to: media)
        let store = RecordStore(directory: temp.appendingPathComponent("records"))
        var record = PlaybackRecord(); record.syncByTrack["bad"] = SubtitleSync(rate: -2)
        try store.save(record, for: media)
        #expect(store.load(for: media) == PlaybackRecord())
    }

    @Test func olderPlaybackRecordsKeepProgressAndSubtitleSync() throws {
        let json = #"{"version":1,"position":42,"duration":100,"subtitleKey":"English","externalSubtitles":["/tmp/test.srt"],"syncByTrack":{"English":{"offset":-1.25,"rate":1.001}}}"#
        let record = try JSONDecoder().decode(PlaybackRecord.self, from: Data(json.utf8))
        #expect(record.resumePosition == 42)
        #expect(record.subtitleKey == "English")
        #expect(record.externalSubtitles == ["/tmp/test.srt"])
        #expect(record.syncByTrack["English"] == SubtitleSync(offset: -1.25, rate: 1.001))
        #expect(record.audioKey == nil)
        #expect(record.audioDelayByTrack.isEmpty)
    }
}
