import CGtk4
import Foundation
import Testing
import PlayerCore
import PlayerEngine
import PlayerPresentation
@testable import PlayerGTK

/// Records the window-level commands instead of touching GTK.
final class RecordingWindow: CommandWindow {
    var calls: [String] = []
    func toggleFullscreen() { calls.append("toggleFullscreen") }
    func exitFullscreen() { calls.append("exitFullscreen") }
    func closeWindow() { calls.append("closeWindow") }
    func quit() { calls.append("quit") }
    func showShortcuts() { calls.append("showShortcuts") }
    func showSettings() { calls.append("showSettings") }
}

/// Records what would be shown in the file manager.
final class RecordingRevealer: FileRevealer {
    var revealed: [[URL]] = []
    func reveal(_ files: [URL]) { revealed.append(files) }
    func openFolder(_ folder: URL) -> Bool { false }
}

/// A model with a loaded file, driven by a fake engine.
final class LoadedPlayer {
    let root = FileManager.default.temporaryDirectory.appendingPathComponent("player-commands-\(UUID().uuidString)")
    let engine = FakePlaybackEngine()
    let scheduler = ManualScheduler()
    let model: PlayerModel
    let window = RecordingWindow()
    let defaults: UserDefaults
    let settings: PlaybackPreferences

    init(chapters: [[String: Any]] = [], revealer: FileRevealer = NoFileRevealer(), capabilities: PlatformCapabilities = .none,
         tracks: [[String: Any]] = [], powerSource: PowerSourceService = AlwaysOnACPower(),
         filePicker: FilePicker = NoFilePicker(), softwareRendering: Bool = false) throws {
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defaults = UserDefaults(suiteName: root.appendingPathComponent("preferences").path)!
        settings = PlaybackPreferences(defaults: defaults)
        let environment = PlatformEnvironment(scheduler: scheduler,
                                              storage: StorageLocations(dataRoot: root.appendingPathComponent("data"),
                                                                        cacheRoot: root.appendingPathComponent("cache"),
                                                                        playbackAttribute: "user.player.tests"),
                                              capabilities: capabilities, revealer: revealer, filePicker: filePicker,
                                              powerSource: powerSource, softwareRendering: softwareRendering)
        model = PlayerModel(environment: environment, settings: settings, engine: engine)
        let file = root.appendingPathComponent("Movie.mkv")
        try Data([0]).write(to: file)
        engine.lists["chapter-list"] = chapters
        model.open(file)
        engine.finishLoading(duration: 1_400, tracks: tracks)
    }

    var file: URL { root.appendingPathComponent("Movie.mkv") }

    deinit { try? FileManager.default.removeItem(at: root) }

    @discardableResult func run(_ id: String) -> Bool {
        PlayerCommands.run(PlayerCommands.command(id)!, model: model, window: window)
    }
}

struct PlayerCommandsTests {
    private var commands: [PlayerCommand] { PlayerCommands.all }

    private func command(triggeredBy trigger: String) -> PlayerCommand? {
        commands.first { $0.triggers.contains(trigger) }
    }

    /// The shortcut table, by command, with its keys written as GTK accelerators.
    private let table: [String: [String]] = [
        "play-pause": ["space", "F8"],
        "seek-backward": ["Left"], "seek-forward": ["Right"],
        "seek-backward-short": ["<Shift>Left"], "seek-forward-short": ["<Shift>Right"],
        "volume-up": ["Up"], "volume-down": ["Down"],
        "mute": ["m"],
        "jump-to-time": ["<Control>j"],
        "skip-segment": ["i"], "dismiss-intro": [], "dismiss-outro": [],
        "previous-frame": ["comma"], "next-frame": ["period"],
        "previous-chapter": ["<Alt>Left"], "next-chapter": ["<Alt>Right"],
        "open": ["<Control>o"],
        "history": ["<Control><Shift>h"],
        "episodes": ["<Control>e"],
        "previous-file": ["p", "F7"], "next-file": ["n", "F9"],
        "show-in-files": ["<Control>r"],
        "close-window": ["<Control>w"],
        "add-bookmark": ["b"],
        "bookmark-time": ["<Control>b"],
        "remove-bookmark": ["<Shift>b"],
        "previous-bookmark": ["<Shift>p"], "next-bookmark": ["<Shift>n"],
        "remove-all-bookmarks": [], "restore-bookmarks": [],
        "next-audio": ["a"],
        "next-subtitle": ["s"],
        "open-subtitles": ["<Control><Shift>o"],
        "subtitle-timing": ["<Control><Alt>s"],
        "visual-subtitle-sync": ["<Control>s"],
        "subtitles-earlier": ["bracketleft"], "subtitles-later": ["bracketright"],
        "audio-earlier": ["braceleft"], "audio-later": ["braceright"],
        "mark-clip-start": ["<Alt>bracketleft"], "mark-clip-end": ["<Alt>bracketright"],
        "export-clip": ["<Control><Alt>e"], "clip-between-bookmarks": [],
        "fullscreen": ["<Control>f", "f", "F11"],
        "exit-fullscreen": ["Escape"],
        "settings": ["<Control>comma"],
        "shortcuts": ["<Control>slash", "<Control>question", "F1"],
        "quit": ["<Control>q"]
    ]

    @Test func subtitleTimingTogglesThePanelAndClosesEpisodes() throws {
        let player = try LoadedPlayer()
        player.model.showEpisodes = true
        player.run("subtitle-timing")
        #expect(player.model.showSubtitles)
        #expect(!player.model.showEpisodes)
        player.run("subtitle-timing")
        #expect(!player.model.showSubtitles)
        let help = PlayerCommands.command("subtitle-timing")?.help
        #expect(help?.title == "Subtitle timing" && help?.keys == "Ctrl+Alt+S")
    }

    @Test func visualSubtitleSyncTogglesOnItsOwn() throws {
        let player = try LoadedPlayer()
        player.model.showSubtitles = true
        player.run("visual-subtitle-sync")
        #expect(player.model.showVisualSubtitleSync)
        #expect(player.model.showSubtitles)
        player.run("visual-subtitle-sync")
        #expect(!player.model.showVisualSubtitleSync)
    }

    @Test func theFocusedTimelineKeepsArrowsAndEscape() {
        #expect(VisualSyncText.timelineKeys == ["Left", "Right", "<Shift>Left", "<Shift>Right", "Escape"])
        // Those keys are also the window's seek and fullscreen keys, which is why the timeline must claim them.
        for key in VisualSyncText.timelineKeys { #expect(command(triggeredBy: key) != nil, "\(key)") }
    }

    @Test func escapeLeavesFullscreenUnlessATimelineDragIsUnderWay() {
        #expect(VisualSyncText.timelineClaims("Left", focused: true, dragging: false))
        #expect(!VisualSyncText.timelineClaims("Left", focused: false, dragging: false))
        #expect(!VisualSyncText.timelineClaims("Escape", focused: true, dragging: false))
        #expect(VisualSyncText.timelineClaims("Escape", focused: true, dragging: true))
        #expect(!VisualSyncText.timelineClaims("space", focused: true, dragging: true))
    }

    @Test func addingASubtitleFileOpensTheTimingPanel() throws {
        let player = try LoadedPlayer()
        player.model.showEpisodes = true
        let subtitles = player.root.appendingPathComponent("Movie.srt")
        try "1\n00:00:01,000 --> 00:00:02,000\nHello\n".write(to: subtitles, atomically: true, encoding: .utf8)
        #expect(player.model.addSubtitle(subtitles))
        #expect(player.model.showSubtitles)
        #expect(!player.model.showEpisodes)
    }

    @Test func everyShortcutHasACommandWithExactlyItsKeys() {
        #expect(Set(commands.map(\.id)) == Set(table.keys))
        for command in commands { #expect(command.triggers == table[command.id], "\(command.id)") }
    }

    @Test func arrowsSeekTenSecondsAndShiftedArrowsFive() throws {
        #expect(command(triggeredBy: "Right")?.id == "seek-forward")
        #expect(command(triggeredBy: "<Shift>Right")?.id == "seek-forward-short")
        let player = try LoadedPlayer()
        player.model.seek(600)
        player.run("seek-forward")
        #expect(player.model.position == 610)
        player.run("seek-forward-short")
        #expect(player.model.position == 615)
        player.run("seek-backward")
        #expect(player.model.position == 605)
        player.run("seek-backward-short")
        #expect(player.model.position == 600)
    }

    @Test func altLeftIsThePreviousChapterAndCtrlShiftHIsHistory() {
        #expect(command(triggeredBy: "<Alt>Left")?.id == "previous-chapter")
        #expect(command(triggeredBy: "<Control><Shift>h")?.id == "history")
    }

    @Test func ctrlEIsTheEpisodesCommand() {
        #expect(command(triggeredBy: "<Control>e")?.id == "episodes")
        #expect(PlayerCommands.command("episodes")?.group == .files)
        #expect(PlayerCommands.command("episodes")?.help == .init(title: "Episodes", keys: "Ctrl+E"))
    }

    @Test func episodesNeedsMediaAndFlipsTheSidebar() throws {
        let player = try LoadedPlayer()
        let episodes = PlayerCommands.command("episodes")!
        #expect(episodes.isAvailable(player.model))
        #expect(!player.model.showEpisodes)
        player.run("episodes")
        #expect(player.model.showEpisodes)
        player.run("episodes")
        #expect(!player.model.showEpisodes)
    }

    @Test func episodesWithNothingLoadedIsConsumedAndChangesNothing() throws {
        let player = try LoadedPlayer()
        player.model.showHistory()
        #expect(player.model.media == nil)
        #expect(!PlayerCommands.command("episodes")!.isAvailable(player.model))
        #expect(player.run("episodes"))
        #expect(!player.model.showEpisodes)
    }

    @Test func historyClosesTheEpisodeSidebar() throws {
        let player = try LoadedPlayer()
        player.run("episodes")
        #expect(player.model.showEpisodes)
        player.run("history")
        #expect(!player.model.showEpisodes)
        #expect(player.model.media == nil)
    }

    @Test func noKeyIsBoundTwice() {
        let canonical = commands.flatMap(\.triggers).map { trigger -> String in
            let parsed = gtk_shortcut_trigger_parse_string(trigger)
            defer { g_object_unref(gpointer(parsed)) }
            let text = gtk_shortcut_trigger_to_string(parsed)!
            defer { g_free(text) }
            return String(cString: text)
        }
        #expect(Set(canonical).count == canonical.count)
    }

    @Test func everyTriggerParsesAsAGTKAccelerator() {
        for trigger in commands.flatMap(\.triggers) {
            let parsed = gtk_shortcut_trigger_parse_string(trigger)
            #expect(parsed != nil, "\(trigger)")
            if let parsed { g_object_unref(gpointer(parsed)) }
        }
    }

    @Test func controlAndFunctionKeysStillWorkWhileTyping() {
        for trigger in ["<Control>o", "<Control><Shift>h", "<Control>q", "<Control>e", "<Control>comma", "F1", "F11"] {
            #expect(PlayerCommands.firesWhileTyping(trigger), "\(trigger)")
        }
        // Plain and Shift/Alt keys type or move the cursor in the field.
        for trigger in ["space", "m", "Left", "<Shift>Left", "<Alt>Left", "bracketleft", "comma"] {
            #expect(!PlayerCommands.firesWhileTyping(trigger), "\(trigger)")
        }
    }

    @Test func noTypingShortcutUsesATextEditingKey() {
        let editing = ["<Control>a", "<Control>c", "<Control>v", "<Control>x", "<Control>z", "<Control><Shift>z"]
        let typing = commands.flatMap(\.triggers).filter(PlayerCommands.firesWhileTyping)
        #expect(Set(typing).isDisjoint(with: editing))
    }

    @Test func clipBetweenBookmarksFollowsThePlayhead() throws {
        let player = try LoadedPlayer(tracks: [["id": 1, "type": "video", "selected": true, "codec": "h264", "ff-index": 0]])
        let between = try #require(PlayerCommands.command("clip-between-bookmarks"))
        player.model.seek(60); player.model.addBookmark()
        player.model.seek(120); player.model.addBookmark()
        player.model.seek(90)
        #expect(between.isAvailable(player.model))
        player.run("clip-between-bookmarks")
        #expect(player.model.showClipExport)
        #expect(player.model.clipExporter.selection?.start == 60)
        #expect(player.model.clipExporter.selection?.end == 120)
        player.model.showClipExport = false
        player.model.seek(130)
        #expect(!between.isAvailable(player.model))
    }

    @Test func aMarkedClipStartCarriesIntoThePanel() throws {
        let player = try LoadedPlayer(tracks: [["id": 1, "type": "video", "selected": true, "codec": "h264", "ff-index": 0]])
        player.model.seek(30)
        #expect(player.run("mark-clip-start"))
        #expect(player.model.clipStart == 30)
        player.run("export-clip")
        #expect(player.model.showClipExport)
        #expect(player.model.clipExporter.selection?.start == 30)
        player.run("export-clip")
        #expect(!player.model.showClipExport)
    }

    @Test func commandsForFeaturesLinuxLacksAreLeftOut() {
        let words = ["picture", "online", "update", "finder"]
        for command in commands {
            let text = "\(command.id) \(command.title) \(command.help?.title ?? "")".lowercased()
            for word in words { #expect(!text.contains(word), "\(command.id) mentions \(word)") }
        }
        // The macOS keys for those features stay free.
        for trigger in ["<Control><Alt>p"] {
            #expect(command(triggeredBy: trigger) == nil, "\(trigger)")
        }
    }

    @Test func everyCommandBelongsToAShortcutGroup() {
        #expect(PlayerCommand.Group.allCases.map(\.rawValue)
            == ["Playback", "Files", "Bookmarks", "Audio & subtitles", "Clip export", "Window & app"])
        #expect(Set(commands.map(\.group)) == Set(PlayerCommand.Group.allCases))
    }

    @Test func shortcutRowsMatchTheShortcutTable() {
        let rows = PlayerCommand.Group.allCases.map { group in
            (group.rawValue, commands.filter { $0.group == group }.compactMap(\.help).map { "\($0.title): \($0.keys)" })
        }
        #expect(rows.map(\.0) == PlayerCommand.Group.allCases.map(\.rawValue))
        #expect(rows.map(\.1) == [
            ["Play / pause: Space, F8", "Seek back / forward 10 s: ← / →", "Seek back / forward 5 s: Shift+← / Shift+→",
             "Volume up / down: ↑ / ↓", "Mute / unmute: M", "Jump to time: Ctrl+J", "Skip intro or outro: I",
             "Previous / next frame: , / .",
             "Previous / next chapter: Alt+← / Alt+→"],
            ["Open media: Ctrl+O", "Playback history: Ctrl+Shift+H", "Episodes: Ctrl+E", "Previous / next file: P / N, F7 / F9",
             "Show in Files: Ctrl+R", "Close window: Ctrl+W"],
            ["Bookmark current time: B", "Bookmark a time: Ctrl+B", "Remove nearest bookmark: Shift+B",
             "Previous / next bookmark: Shift+P / Shift+N"],
            ["Next audio track: A", "Next subtitle track / off: S", "Open subtitle file: Ctrl+Shift+O",
             "Subtitle timing: Ctrl+Alt+S", "Visual subtitle sync: Ctrl+S", "Subtitles earlier / later: [ / ]", "Audio earlier / later: Shift+[ / Shift+]"],
            ["Mark clip start / end: Alt+[ / Alt+]", "Export clip: Ctrl+Alt+E"],
            ["Toggle fullscreen: Ctrl+F, F, F11", "Exit fullscreen: Esc", "Settings: Ctrl+,", "Keyboard shortcuts: Ctrl+/, Ctrl+?, F1", "Quit: Ctrl+Q"]
        ])
    }

    @Test func ctrlCommaOpensSettingsWithOrWithoutMedia() throws {
        #expect(commands.filter { $0.triggers.contains("<Control>comma") }.map(\.id) == ["settings"])
        let settings = try #require(PlayerCommands.command("settings"))
        #expect(settings.title == "Settings\u{2026}")
        #expect(settings.group == .windowAndApp)
        let player = try LoadedPlayer()
        player.run("settings")
        player.model.showHistory()
        #expect(player.model.media == nil)
        #expect(settings.isAvailable(player.model))
        player.run("settings")
        #expect(player.window.calls == ["showSettings", "showSettings"])
    }

    @Test func iSkipsTheIntroOrOutro() {
        #expect(commands.filter { $0.triggers.contains("i") }.map(\.id) == ["skip-segment"])
        let skip = PlayerCommands.command("skip-segment")
        #expect(skip?.title == "Skip Intro or Outro")
        #expect(skip?.group == .playback)
    }

    @Test func skipWithNothingToSkipIsConsumedAndChangesNothing() throws {
        let player = try LoadedPlayer()
        player.force(intro: IntroInterval(start: 70, end: 160))
        player.model.seek(600)
        #expect(!PlayerCommands.command("skip-segment")!.isAvailable(player.model))
        #expect(player.run("skip-segment"))
        #expect(player.model.position == 600)
    }

    @Test func skipInsideTheIntroSeeksToItsEnd() throws {
        let player = try LoadedPlayer()
        player.force(intro: IntroInterval(start: 70, end: 160), outro: IntroInterval(start: 1_300, end: 1_380))
        player.model.seek(90)
        #expect(PlayerCommands.command("skip-segment")!.isAvailable(player.model))
        player.run("skip-segment")
        #expect(player.model.position == 160)
        player.model.seek(1_350)
        player.run("skip-segment")
        #expect(player.model.position == 1_380)
    }

    @Test func dismissTogglesBetweenDismissAndRestore() throws {
        let player = try LoadedPlayer()
        let dismiss = PlayerCommands.command("dismiss-intro")!
        #expect(!dismiss.isAvailable(player.model))
        player.force(intro: IntroInterval(start: 70, end: 160))
        #expect(dismiss.isAvailable(player.model))
        #expect(dismiss.title(for: player.model) == "Dismiss Intro")
        player.run("dismiss-intro")
        #expect(player.model.introDismissed && player.model.playbackIntro == nil)
        #expect(dismiss.isAvailable(player.model))
        #expect(dismiss.title(for: player.model) == "Restore Intro Detection")
        // Restoring clears the stored dismissal and detects again.
        player.run("dismiss-intro")
        #expect(!player.model.introDismissed)
        #expect(player.model.playbackIntro == IntroInterval(start: 70, end: 160))
        #expect(dismiss.title(for: player.model) == "Dismiss Intro")
    }

    @Test func dismissOutroFollowsItsOwnSegment() throws {
        let player = try LoadedPlayer()
        let dismiss = PlayerCommands.command("dismiss-outro")!
        player.force(intro: IntroInterval(start: 70, end: 160))
        #expect(!dismiss.isAvailable(player.model))
        player.force(outro: IntroInterval(start: 1_300, end: 1_380))
        #expect(dismiss.title(for: player.model) == "Dismiss Outro")
        player.run("dismiss-outro")
        #expect(player.model.outroDismissed)
        #expect(dismiss.title(for: player.model) == "Restore Outro Detection")
        player.run("dismiss-outro")
        #expect(player.model.playbackOutro == IntroInterval(start: 1_300, end: 1_380))
    }

    @Test func dismissIsUnavailableWithNothingLoaded() throws {
        let player = try LoadedPlayer()
        player.force(intro: IntroInterval(start: 70, end: 160), outro: IntroInterval(start: 1_300, end: 1_380))
        player.run("dismiss-intro")
        player.model.showHistory()
        for id in ["skip-segment", "dismiss-intro", "dismiss-outro"] {
            #expect(!PlayerCommands.command(id)!.isAvailable(player.model), "\(id)")
        }
    }

    @Test func actionNamesAreWindowActions() {
        #expect(PlayerCommands.command("remove-all-bookmarks")?.actionName == "win.remove-all-bookmarks")
        #expect(Set(commands.map(\.actionName)).count == commands.count)
    }

    @Test func chapterKeysWithoutChaptersAreConsumedAndDoNothing() throws {
        let player = try LoadedPlayer()
        player.model.seek(600)
        for id in ["previous-chapter", "next-chapter"] {
            #expect(!PlayerCommands.command(id)!.isAvailable(player.model))
            #expect(player.run(id))
        }
        #expect(player.model.position == 600)
        #expect(player.model.media != nil)
    }

    @Test func chapterKeysMoveBetweenChapters() throws {
        let player = try LoadedPlayer(chapters: [["time": 0.0, "title": "Opening"], ["time": 900.0, "title": "Part B"]])
        player.model.seek(600)
        #expect(PlayerCommands.command("next-chapter")!.isAvailable(player.model))
        player.run("next-chapter")
        #expect(player.model.position == 900)
    }

    @Test func bookmarkCommandsFollowTheModelsConditions() throws {
        let player = try LoadedPlayer()
        let removeAll = PlayerCommands.command("remove-all-bookmarks")!, restore = PlayerCommands.command("restore-bookmarks")!
        #expect(!removeAll.isAvailable(player.model) && !restore.isAvailable(player.model))
        player.model.seek(600)
        player.run("add-bookmark")
        #expect(player.model.bookmarkList.items.map(\.time) == [600])
        #expect(removeAll.isAvailable(player.model))
        player.run("remove-all-bookmarks")
        #expect(player.model.bookmarkList.items.isEmpty && restore.isAvailable(player.model))
        player.run("restore-bookmarks")
        #expect(player.model.bookmarkList.items.map(\.time) == [600])
    }

    @Test func showInFilesRevealsTheOpenFile() throws {
        let revealer = RecordingRevealer()
        let player = try LoadedPlayer(revealer: revealer)
        player.run("show-in-files")
        #expect(revealer.revealed == [[player.file]])
    }

    @Test func timeDialogCommandsAskTheModelForTheirDialog() throws {
        let player = try LoadedPlayer()
        player.run("jump-to-time")
        #expect(player.model.showJumpToTime)
        player.run("bookmark-time")
        #expect(player.model.showBookmarkTime)
    }

    @Test func windowCommandsGoToTheWindow() throws {
        let player = try LoadedPlayer()
        for id in ["fullscreen", "close-window", "quit", "shortcuts", "settings"] { player.run(id) }
        #expect(player.window.calls == ["toggleFullscreen", "closeWindow", "quit", "showShortcuts", "showSettings"])
        // Escape only leaves fullscreen.
        #expect(player.run("exit-fullscreen"))
        #expect(player.window.calls.count == 5)
        player.model.isFullscreen = true
        player.run("exit-fullscreen")
        #expect(player.window.calls.last == "exitFullscreen")
    }

    @Test func shortcutsDialogSectionsFollowTheMacOSLayout() {
        let sections = ShortcutsDialog.sections()
        #expect(sections.map(\.title) == ["Playback", "Files", "Bookmarks", "Audio & subtitles", "Clip export", "Window & app"])
        #expect(ShortcutsDialog.leftColumn == ["Playback", "Files", "Bookmarks"])
        let titles = sections.flatMap(\.rows).map(\.title)
        let playback = sections.first { $0.title == "Playback" }?.rows ?? []
        #expect(playback.contains(.init(title: "Skip intro or outro", keys: "I")))
        #expect(titles.count == commands.compactMap(\.help).count)
        // Deferred features and key-less commands have no row.
        for hidden in ["Dismiss", "Picture", "Remove all", "Restore", "Between Bookmarks"] {
            #expect(!titles.contains { $0.contains(hidden) })
        }
    }

    @Test func shortcutsDialogRowsFollowTheCatalog() {
        let extra = PlayerCommand(id: "extra", title: "Extra", group: .files, triggers: ["<Control>F12"],
                                  help: .init(title: "Extra", keys: "Ctrl+F12"), isAvailable: { _ in true }, perform: { _, _ in })
        let keyless = PlayerCommand(id: "keyless", title: "Keyless", group: .files, triggers: [], help: nil,
                                    isAvailable: { _ in true }, perform: { _, _ in })
        let files = ShortcutsDialog.sections(from: commands + [extra, keyless]).first { $0.title == "Files" }
        #expect(files?.rows.last == .init(title: "Extra", keys: "Ctrl+F12"))
        #expect(files?.rows.count == 7)
    }

    @Test func shortcutKeysRenderAlternativesSeparatedByDots() {
        let rows = ShortcutsDialog.sections().flatMap(\.rows)
        func keys(_ title: String) -> String? { rows.first { $0.title == title }?.keys }
        #expect(keys("Previous / next file") == "P / N \u{00B7} F7 / F9")
        #expect(keys("Play / pause") == "Space \u{00B7} F8")
        #expect(keys("Previous / next frame") == ", / .")
        #expect(keys("Keyboard shortcuts") == "Ctrl+/ \u{00B7} Ctrl+? \u{00B7} F1")
        #expect(keys("Settings") == "Ctrl+,")
        #expect(keys("Seek back / forward 5 s") == "Shift+\u{2190} / Shift+\u{2192}")
    }
}
