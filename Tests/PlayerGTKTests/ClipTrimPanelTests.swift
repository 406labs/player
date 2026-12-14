import Foundation
import Testing
import PlayerCore
import PlayerEngine
import PlayerPresentation
@testable import PlayerGTK

/// Hands back a fixed folder, as if the user chose it.
private final class FolderPicker: FilePicker {
    let url: URL
    init(_ url: URL) { self.url = url }
    func pickMedia(title: String, extensions: [String], completion: @escaping (URL?) -> Void) { completion(nil) }
    func pickSaveLocation(suggestedName: String, extensions: [String], completion: @escaping (URL?) -> Void) { completion(nil) }
    func pickFolder(title: String, prompt: String, completion: @escaping (URL?) -> Void) { completion(url) }
}

final class ClipTrimPanelTests {
    private let folder = FileManager.default.temporaryDirectory.appendingPathComponent("player-clip-panel-\(UUID().uuidString)")
    init() throws { try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true) }
    deinit { try? FileManager.default.removeItem(at: folder) }

    private static let tracks: [[String: Any]] = [
        ["id": 1, "type": "video", "selected": true, "codec": "h264", "ff-index": 0],
        ["id": 1, "type": "audio", "selected": true, "codec": "aac", "ff-index": 1, "title": "Commentary"]
    ]

    // MARK: - Wording

    @Test func reusedTrackIDsRefreshTheSubtitleMenu() {
        let first = MediaTrack(["id": 1, "type": "sub", "title": "English"])
        let second = MediaTrack(["id": 1, "type": "sub", "title": "Spanish"])
        let original = ClipSubtitleChoice.choices([first]) { _ in true }
        let renamed = ClipSubtitleChoice.choices([second]) { _ in true }
        let unavailable = ClipSubtitleChoice.choices([second]) { _ in false }
        #expect(original.map(\.id) == renamed.map(\.id))
        #expect(original != renamed)
        #expect(renamed.map(\.label) == ["No subtitles", "Spanish"])
        #expect(renamed != unavailable)
        #expect(unavailable.last?.available == false)
    }

    @Test func statusLineShowsErrorsInvalidRangesResultsOrTheHint() {
        #expect(ClipExportText.status(error: "Export cancelled.", validRange: false, outputs: 2) == "Export cancelled.")
        #expect(ClipExportText.status(error: nil, validRange: false, outputs: 0)
            == "Enter valid start and end times, with the end after the start and within this file.")
        #expect(ClipExportText.status(error: nil, validRange: true, outputs: 2) == "Exported 2 file(s)")
        #expect(ClipExportText.status(error: nil, validRange: true, outputs: 0)
            == "Drag the handles to trim, the top of the selection to move it, or the pictures to scrub. − / + adjusts one frame.")
    }

    @Test func statusBarFollowsTheExport() {
        #expect(ClipExportText.bar(running: true, cancelling: false, progress: 0.426, error: nil) == "Exporting clip · 42%")
        #expect(ClipExportText.bar(running: true, cancelling: true, progress: 0.4, error: nil) == "Cancelling export…")
        #expect(ClipExportText.bar(running: false, cancelling: false, progress: 1, error: nil) == "Clip exported")
        #expect(ClipExportText.bar(running: false, cancelling: false, progress: 0, error: "Disk full") == "Disk full")
    }

    @Test func controlsUseTheMacOSLabels() {
        #expect(ClipExportText.field(.start) == "Clip start")
        #expect(ClipExportText.back(.end) == "Move end back one frame")
        #expect(ClipExportText.forward(.start) == "Move start forward one frame")
        #expect(ClipExportText.toPlayhead(.end) == "Set end to the playhead")
        #expect(ClipExportText.close(running: true) == "Hide export progress")
        #expect(ClipExportText.close(running: false) == "Close clip editor")
        #expect(ClipExportText.cancel(cancelling: true) == "Cancelling…")
        #expect(ClipExportText.subtitle("Signs", available: false) == "Signs · unavailable as SRT")
        #expect(ClipExportText.subtitle("English", available: true) == "English")
    }

    // MARK: - Keys

    @Test func theFocusedTimelineTakesOnlyTheArrows() {
        #expect(ClipPanelKeys.timelineClaims("Left", focused: true))
        #expect(ClipPanelKeys.timelineClaims("<Shift>Right", focused: true))
        #expect(!ClipPanelKeys.timelineClaims("Left", focused: false))
        #expect(!ClipPanelKeys.timelineClaims("Escape", focused: true))
        #expect(!ClipPanelKeys.timelineClaims("space", focused: true))
    }

    @Test func escapeClosesThePanelUnlessTypingOrCancellingASubtitleDrag() {
        #expect(ClipPanelKeys.escapeClosesPanel(open: true, editing: false, visualDragging: false, fromWindow: true))
        #expect(!ClipPanelKeys.escapeClosesPanel(open: true, editing: true, visualDragging: false, fromWindow: true))
        #expect(!ClipPanelKeys.escapeClosesPanel(open: true, editing: false, visualDragging: true, fromWindow: true))
        #expect(!ClipPanelKeys.escapeClosesPanel(open: false, editing: false, visualDragging: false, fromWindow: true))
        // Escape that closes a drop-down list or menu leaves the panel open.
        #expect(!ClipPanelKeys.escapeClosesPanel(open: true, editing: false, visualDragging: false, fromWindow: false))
    }

    // MARK: - What the panel's controls do

    @Test func openingPausesAndAnEnteredEndMovesTheSelection() throws {
        let player = try LoadedPlayer(tracks: Self.tracks)
        player.model.paused = false
        player.model.openClipExport()
        #expect(player.model.showClipExport)
        #expect(player.model.paused)
        #expect(player.model.clipExporter.audioTitle.contains("Commentary"))
        player.model.adjustClipEdge(.end, to: 10)
        #expect(abs((player.model.clipExporter.selection?.end ?? 0) - 10) < 0.05)
        #expect(ClipExportText.length(player.model.clipExporter.rangeDuration) == "00:10.000")
    }

    private static let ffmpeg = ["/usr/bin/ffmpeg", "/usr/local/bin/ffmpeg"].first { FileManager.default.isExecutableFile(atPath: $0) }

    @Test(.enabled(if: ffmpeg != nil, "needs ffmpeg to make and cut a video"))
    func exportingWritesAFolderThatShowExportedFilesReveals() async throws {
        let video = folder.appendingPathComponent("Movie.mp4")
        let encode = Process()
        encode.executableURL = URL(fileURLWithPath: Self.ffmpeg!)
        encode.arguments = ["-nostdin", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc=size=160x90:rate=10",
                            "-f", "lavfi", "-i", "sine=frequency=440", "-t", "4", "-pix_fmt", "yuv420p", "-shortest", video.path]
        try encode.run(); encode.waitUntilExit()
        let output = folder.appendingPathComponent("out")
        try FileManager.default.createDirectory(at: output, withIntermediateDirectories: true)
        let revealer = RecordingRevealer()
        let scheduler = ManualScheduler()
        let environment = PlatformEnvironment(scheduler: scheduler,
                                              storage: StorageLocations(dataRoot: folder.appendingPathComponent("data"),
                                                                        cacheRoot: folder.appendingPathComponent("cache"),
                                                                        playbackAttribute: "user.player.tests"),
                                              capabilities: .none, revealer: revealer, filePicker: FolderPicker(output))
        let exporter = ClipExportController(environment: environment, ffmpeg: { Self.ffmpeg })
        exporter.prepare(source: ClipExportSource(media: video, duration: 4, videoStream: 0, audioStream: 1),
                         audioTitle: "Audio", start: 1, end: 2, position: 1)
        exporter.chooseDestination()
        for _ in 0..<500 where exporter.running || exporter.outputs.isEmpty && exporter.error == nil {
            try await Task.sleep(nanoseconds: 20_000_000)
            scheduler.advance(by: 0)
        }
        #expect(exporter.error == nil)
        #expect(exporter.outputs.count == 1)
        #expect(exporter.outputs.allSatisfy { $0.path.hasPrefix(output.path) })
        exporter.reveal()
        #expect(revealer.revealed == [exporter.outputs])
    }
}
