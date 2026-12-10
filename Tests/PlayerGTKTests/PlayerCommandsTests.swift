import CGtk4
import Foundation
import Testing
import PlayerCore
import PlayerEngine
import PlayerPresentation
@testable import PlayerGTK

/// Records the window-level commands instead of touching GTK.
private final class RecordingWindow: CommandWindow {
    var calls: [String] = []
    func toggleFullscreen() { calls.append("toggleFullscreen") }
    func exitFullscreen() { calls.append("exitFullscreen") }
    func closeWindow() { calls.append("closeWindow") }
    func quit() { calls.append("quit") }
    func showShortcuts() { calls.append("showShortcuts") }
}

/// A model with a loaded file, driven by a fake engine.
private final class LoadedPlayer {
    let root = FileManager.default.temporaryDirectory.appendingPathComponent("player-commands-\(UUID().uuidString)")
    let engine = FakePlaybackEngine()
    let model: PlayerModel
    let window = RecordingWindow()

    init(chapters: [[String: Any]] = []) throws {
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        let settings = PlaybackPreferences(defaults: UserDefaults(suiteName: root.appendingPathComponent("preferences").path)!)
        let environment = PlatformEnvironment(scheduler: ManualScheduler(),
                                              storage: StorageLocations(dataRoot: root.appendingPathComponent("data"),
                                                                        cacheRoot: root.appendingPathComponent("cache"),
                                                                        playbackAttribute: "user.player.tests"),
                                              capabilities: .none)
        model = PlayerModel(environment: environment, settings: settings, engine: engine)
        let file = root.appendingPathComponent("Movie.mkv")
        try Data([0]).write(to: file)
        engine.lists["chapter-list"] = chapters
        model.open(file)
        engine.finishLoading(duration: 1_400)
    }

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
        "previous-frame": ["comma"], "next-frame": ["period"],
        "previous-chapter": ["<Alt>Left"], "next-chapter": ["<Alt>Right"],
        "open": ["<Control>o"],
        "history": ["<Control><Shift>h"],
        "previous-file": ["p", "F7"], "next-file": ["n", "F9"],
        "close-window": ["<Control>w"],
        "add-bookmark": ["b"],
        "bookmark-time": ["<Control>b"],
        "remove-bookmark": ["<Shift>b"],
        "previous-bookmark": ["<Shift>p"], "next-bookmark": ["<Shift>n"],
        "remove-all-bookmarks": [], "restore-bookmarks": [],
        "next-audio": ["a"],
        "next-subtitle": ["s"],
        "open-subtitles": ["<Control><Shift>o"],
        "subtitles-earlier": ["bracketleft"], "subtitles-later": ["bracketright"],
        "audio-earlier": ["braceleft"], "audio-later": ["braceright"],
        "fullscreen": ["<Control>f", "f", "F11"],
        "exit-fullscreen": ["Escape"],
        "shortcuts": ["<Control>slash", "<Control>question", "F1"],
        "quit": ["<Control>q"]
    ]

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

    @Test func commandsForFeaturesLinuxLacksAreLeftOut() {
        let words = ["intro", "outro", "episode", "timing", "sync", "clip", "picture", "settings", "online", "update", "finder"]
        for command in commands {
            let text = "\(command.id) \(command.title) \(command.help?.title ?? "")".lowercased()
            for word in words { #expect(!text.contains(word), "\(command.id) mentions \(word)") }
        }
        // The macOS keys for those features stay free.
        for trigger in ["i", "<Control>e", "<Control>s", "<Alt>bracketleft", "<Alt>bracketright",
                        "<Control><Alt>e", "<Control><Alt>p", "<Control><Alt>s", "<Control>comma"] {
            #expect(command(triggeredBy: trigger) == nil, "\(trigger)")
        }
    }

    @Test func everyCommandBelongsToAShortcutGroup() {
        #expect(PlayerCommand.Group.allCases.map(\.rawValue) == ["Playback", "Files", "Bookmarks", "Audio & subtitles", "Window & app"])
        #expect(Set(commands.map(\.group)) == Set(PlayerCommand.Group.allCases))
    }

    @Test func shortcutRowsMatchTheShortcutTable() {
        let rows = PlayerCommand.Group.allCases.map { group in
            (group.rawValue, commands.filter { $0.group == group }.compactMap(\.help).map { "\($0.title): \($0.keys)" })
        }
        #expect(rows.map(\.0) == PlayerCommand.Group.allCases.map(\.rawValue))
        #expect(rows.map(\.1) == [
            ["Play / pause: Space, F8", "Seek back / forward 10 s: ← / →", "Seek back / forward 5 s: Shift+← / Shift+→",
             "Volume up / down: ↑ / ↓", "Mute / unmute: M", "Jump to time: Ctrl+J", "Previous / next frame: , / .",
             "Previous / next chapter: Alt+← / Alt+→"],
            ["Open media: Ctrl+O", "Playback history: Ctrl+Shift+H", "Previous / next file: P / N, F7 / F9",
             "Close window: Ctrl+W"],
            ["Bookmark current time: B", "Bookmark a time: Ctrl+B", "Remove nearest bookmark: Shift+B",
             "Previous / next bookmark: Shift+P / Shift+N"],
            ["Next audio track: A", "Next subtitle track / off: S", "Open subtitle file: Ctrl+Shift+O",
             "Subtitles earlier / later: [ / ]", "Audio earlier / later: Shift+[ / Shift+]"],
            ["Toggle fullscreen: Ctrl+F, F, F11", "Exit fullscreen: Esc", "Keyboard shortcuts: Ctrl+/, Ctrl+?, F1", "Quit: Ctrl+Q"]
        ])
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

    @Test func timeDialogCommandsAskTheModelForTheirDialog() throws {
        let player = try LoadedPlayer()
        player.run("jump-to-time")
        #expect(player.model.showJumpToTime)
        player.run("bookmark-time")
        #expect(player.model.showBookmarkTime)
    }

    @Test func windowCommandsGoToTheWindow() throws {
        let player = try LoadedPlayer()
        for id in ["fullscreen", "close-window", "quit", "shortcuts"] { player.run(id) }
        #expect(player.window.calls == ["toggleFullscreen", "closeWindow", "quit", "showShortcuts"])
        // Escape only leaves fullscreen.
        #expect(player.run("exit-fullscreen"))
        #expect(player.window.calls.count == 4)
        player.model.isFullscreen = true
        player.run("exit-fullscreen")
        #expect(player.window.calls.last == "exitFullscreen")
    }
}
