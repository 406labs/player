import Foundation
import Testing
import PlayerCore
import PlayerEngine
import PlayerPresentation
@testable import PlayerGTK

/// Hands back a fixed save location, as if the user chose it.
private final class SavePicker: FilePicker {
    let url: URL
    init(_ url: URL) { self.url = url }
    func pickMedia(title: String, extensions: [String], completion: @escaping (URL?) -> Void) { completion(nil) }
    func pickSaveLocation(suggestedName: String, extensions: [String], completion: @escaping (URL?) -> Void) { completion(url) }
    func pickFolder(title: String, prompt: String, completion: @escaping (URL?) -> Void) { completion(nil) }
}

final class SubtitleTimingPanelTests {
    private let folder = FileManager.default.temporaryDirectory.appendingPathComponent("player-subtitle-timing-\(UUID().uuidString)")

    init() throws { try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true) }
    deinit { try? FileManager.default.removeItem(at: folder) }

    /// An SRT with one line at each of `starts` seconds, each lasting a second.
    private func subtitles(_ starts: [Double], name: String = "Movie.srt") throws -> URL {
        func stamp(_ seconds: Double) -> String {
            let ms = Int((seconds * 1000).rounded())
            return String(format: "%02d:%02d:%02d,%03d", ms / 3_600_000, ms / 60_000 % 60, ms / 1000 % 60, ms % 1000)
        }
        let text = starts.enumerated().map { "\($0.offset + 1)\n\(stamp($0.element)) --> \(stamp($0.element + 1))\nLine \($0.offset + 1)\n" }
            .joined(separator: "\n")
        let url = folder.appendingPathComponent(name)
        try text.write(to: url, atomically: true, encoding: .utf8)
        return url
    }

    /// A player with `file` as its selected external subtitle track, once its lines are read.
    private func player(subtitles file: URL, picker: FilePicker = NoFilePicker()) async throws -> LoadedPlayer {
        let player = try LoadedPlayer(tracks: [
            ["id": 1, "type": "video", "selected": true, "codec": "h264"],
            ["id": 1, "type": "sub", "selected": true, "codec": "subrip", "external-filename": file.path]
        ], filePicker: picker)
        try await settle(player) { !$0.model.cues.isEmpty || $0.model.transcriptStatus != "Reading subtitle lines…" }
        return player
    }

    /// Runs the player's scheduled work until `done`, as the transcript is read on a background queue.
    private func settle(_ player: LoadedPlayer, until done: (LoadedPlayer) -> Bool) async throws {
        for _ in 0..<200 where !done(player) {
            try await Task.sleep(nanoseconds: 10_000_000)
            player.scheduler.advance(by: 0)
        }
    }

    // MARK: - Wording

    @Test func matchLabelUsesTheSharedClockTime() {
        #expect(SubtitleTimingText.match(754.5) == "Match to 12:34")
        #expect(SubtitleTimingText.match(3_725) == "Match to 1:02:05")
    }

    @Test func delayShowsTheOffsetAndOnlyMentionsDriftWhenCorrected() {
        var sync = SubtitleSync()
        #expect(SubtitleTimingText.delay(sync) == "+0.00 s")
        sync.offset = 1.25
        #expect(SubtitleTimingText.delay(sync) == "+1.25 s")
        sync.offset = -0.1
        #expect(SubtitleTimingText.delay(sync) == "-0.10 s")
        sync.rate = 1.001
        #expect(SubtitleTimingText.delay(sync) == "-0.10 s, drift corrected")
    }

    @Test func otherLabelsMatchTheMacPanel() {
        #expect(SubtitleTimingText.track(nil) == "Subtitles off")
        #expect(SubtitleTimingText.audioTiming(0.3) == "Audio timing: +0.30 s")
        #expect(SubtitleTimingText.export(busy: false) == "Export synced subtitles…")
        #expect(SubtitleTimingText.export(busy: true) == "Exporting…")
        #expect(SubtitleTimingText.matchSecond == "Match second point to fix drift")
    }

    // MARK: - What the panel's buttons do

    /// Pausing 2 s after a line starts and matching it moves every line 2 s later, and the file keeps it.
    @Test func matchingALineSetsTheOffsetAndKeepsItForTheFile() async throws {
        let file = try subtitles([10, 20, 30])
        let player = try await player(subtitles: file)
        #expect(player.model.cues.count == 3)
        player.model.selectedCueID = player.model.cues[0].id
        player.engine.numbers["time-pos"] = 12
        player.model.matchSelected()
        #expect(abs(player.model.sync.offset - 2) < 0.001)
        #expect(player.engine.lastSet("sub-delay").flatMap(Double.init).map { abs($0 - 2) < 0.001 } == true)
        player.model.showHistory()
        player.model.open(player.file)
        player.engine.finishLoading(duration: 1_400, tracks: [
            ["id": 1, "type": "sub", "selected": true, "codec": "subrip", "external-filename": file.path]
        ])
        #expect(abs(player.model.sync.offset - 2) < 0.001)
    }

    /// Lines that drift from on time at the start to 3 s late at 1,000 s line up after two matches.
    @Test func aSecondMatchFixesGradualDrift() async throws {
        let player = try await player(subtitles: try subtitles([10, 500, 1_000]))
        let cues = player.model.cues
        player.model.selectedCueID = cues[0].id
        player.engine.numbers["time-pos"] = 10
        player.model.matchSelected()
        #expect(player.model.hasFirstAnchor)
        player.model.selectedCueID = cues[2].id
        player.engine.numbers["time-pos"] = 1_003
        player.model.matchSelected(secondPoint: true)
        let sync = player.model.sync
        #expect(sync.rate != 1)
        #expect(abs(10 * sync.rate + sync.offset - 10) < 0.01)
        #expect(abs(1_000 * sync.rate + sync.offset - 1_003) < 0.01)
        #expect(abs(500 * sync.rate + sync.offset - 501.5) < 0.05)
    }

    /// A track with no readable text says so, and its timing can still be nudged.
    @Test func unreadableTracksStillNudge() async throws {
        let file = folder.appendingPathComponent("Movie.srt")
        try Data([0xFF, 0x00, 0x13]).write(to: file)
        let player = try await player(subtitles: file)
        #expect(player.model.cues.isEmpty)
        #expect(player.model.transcriptStatus.hasPrefix("No readable text in this track."))
        player.model.nudge(0.1)
        #expect(abs(player.model.sync.offset - 0.1) < 0.001)
    }

    /// Exporting writes shifted times to the chosen file and leaves the original untouched.
    @Test func exportWritesSyncedSRTAndKeepsTheOriginal() async throws {
        let file = try subtitles([10, 20])
        let original = try Data(contentsOf: file)
        let destination = folder.appendingPathComponent("Movie.synced.srt")
        let player = try await player(subtitles: file, picker: SavePicker(destination))
        player.model.selectedCueID = player.model.cues[0].id
        player.engine.numbers["time-pos"] = 12
        player.model.matchSelected()
        player.model.exportSubtitles()
        try await settle(player) { _ in FileManager.default.fileExists(atPath: destination.path) && !player.model.exportingSubtitles }
        let exported = try String(contentsOf: destination, encoding: .utf8)
        #expect(exported.contains("00:00:12,000 --> 00:00:13,000"))
        #expect(exported.contains("00:00:22,000 --> 00:00:23,000"))
        #expect(try Data(contentsOf: file) == original)
    }
}
