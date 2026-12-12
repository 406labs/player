import PlayerCore
import PlayerPresentation

/// The window-level work a command can ask for.
protocol CommandWindow: AnyObject {
    func toggleFullscreen()
    func exitFullscreen()
    func closeWindow()
    func quit()
    func showShortcuts()
    func showSettings()
}

/// One command: its keys, where it is listed, when it applies and what it does.
struct PlayerCommand {
    /// The sections of the keyboard shortcuts window, in order.
    enum Group: String, CaseIterable {
        case playback = "Playback", files = "Files", bookmarks = "Bookmarks"
        case audioAndSubtitles = "Audio & subtitles", clip = "Clip export", windowAndApp = "Window & app"
    }

    /// A row of the shortcuts window. Paired commands put it on the first of the pair.
    struct Help: Equatable {
        let title: String
        let keys: String
    }

    /// Also the name of its `GAction` on the window.
    let id: String
    /// The menu title.
    let title: String
    let group: Group
    /// GTK accelerators. Shifted symbols use the shifted keyval, so Shift+[ is `braceleft`.
    let triggers: [String]
    let help: Help?
    let isAvailable: (PlayerModel) -> Bool
    let perform: (PlayerModel, CommandWindow) -> Void
    /// The menu title for the model's state, when it differs from `title`.
    var stateTitle: ((PlayerModel) -> String)? = nil

    func title(for model: PlayerModel) -> String { stateTitle?(model) ?? title }

    /// For binding menu items to the command.
    var actionName: String { "win.\(id)" }
}

/// Every Linux command. Keys, menus and the shortcuts window all read this list.
enum PlayerCommands {
    static func command(_ id: String) -> PlayerCommand? { all.first { $0.id == id } }

    /// Ctrl and function-key shortcuts still work while a text field has focus, such as the history
    /// search; plain, Shift and Alt keys stay with the field, where they type or move the cursor.
    static func firesWhileTyping(_ trigger: String) -> Bool {
        trigger.contains("<Control>") || (trigger.first == "F" && trigger.dropFirst().allSatisfy(\.isNumber) && trigger.count > 1)
    }

    /// Performs the command when it applies. Its keys are consumed either way, so nothing else acts on them.
    @discardableResult
    static func run(_ command: PlayerCommand, model: PlayerModel, window: CommandWindow) -> Bool {
        if command.isAvailable(model) { command.perform(model, window) }
        return true
    }

    private typealias Group = PlayerCommand.Group
    private typealias Help = PlayerCommand.Help

    private static func entry(_ id: String, _ title: String, _ group: Group, _ triggers: [String], _ help: Help? = nil,
                              when isAvailable: @escaping (PlayerModel) -> Bool = { _ in true },
                              stateTitle: ((PlayerModel) -> String)? = nil,
                              _ perform: @escaping (PlayerModel, CommandWindow) -> Void) -> PlayerCommand {
        PlayerCommand(id: id, title: title, group: group, triggers: triggers, help: help, isAvailable: isAvailable, perform: perform,
                      stateTitle: stateTitle)
    }

    /// Dismissing hides a detected segment for the file; on a dismissed one the same item restores detection.
    private static func dismissal(_ kind: EpisodeSegmentKind) -> PlayerCommand {
        let dismissed: (PlayerModel) -> Bool = { kind == .intro ? $0.introDismissed : $0.outroDismissed }
        let detected: (PlayerModel) -> Bool = { (kind == .intro ? $0.playbackIntro : $0.playbackOutro) != nil }
        return entry("dismiss-\(kind.rawValue)", "Dismiss \(kind.title)", .playback, [], when: { model in
            model.loaded && (dismissed(model) || detected(model))
        }, stateTitle: { dismissed($0) ? "Restore \(kind.title) Detection" : "Dismiss \(kind.title)" }) { model, _ in
            if !dismissed(model) { model.dismissSegment(kind) }
            else if kind == .intro { model.detectIntro(reset: true) }
            else { model.detectOutro(reset: true) }
        }
    }

    private static let hasMedia: (PlayerModel) -> Bool = { $0.media != nil }

    static let all: [PlayerCommand] = [
        entry("play-pause", "Play/Pause", .playback, ["space", "F8"], Help(title: "Play / pause", keys: "Space, F8"),
              when: hasMedia) { model, _ in model.togglePause() },
        entry("seek-backward", "Back 10 Seconds", .playback, ["Left"], Help(title: "Seek back / forward 10 s", keys: "← / →"),
              when: hasMedia) { model, _ in model.skip(-10) },
        entry("seek-forward", "Forward 10 Seconds", .playback, ["Right"], when: hasMedia) { model, _ in model.skip(10) },
        entry("seek-backward-short", "Back 5 Seconds", .playback, ["<Shift>Left"],
              Help(title: "Seek back / forward 5 s", keys: "Shift+← / Shift+→"), when: hasMedia) { model, _ in model.skip(-5) },
        entry("seek-forward-short", "Forward 5 Seconds", .playback, ["<Shift>Right"], when: hasMedia) { model, _ in model.skip(5) },
        entry("volume-up", "Volume Up", .playback, ["Up"], Help(title: "Volume up / down", keys: "↑ / ↓")) { model, _ in
            model.volume = min(100, model.volume + 5)
        },
        entry("volume-down", "Volume Down", .playback, ["Down"]) { model, _ in model.volume = max(0, model.volume - 5) },
        entry("mute", "Mute", .playback, ["m"], Help(title: "Mute / unmute", keys: "M")) { model, _ in model.toggleMute() },
        entry("jump-to-time", "Jump to Time…", .playback, ["<Control>j"], Help(title: "Jump to time", keys: "Ctrl+J"),
              when: { $0.canJumpToTime }) { model, _ in model.showJumpToTime = true },
        entry("skip-segment", "Skip Intro or Outro", .playback, ["i"], Help(title: "Skip intro or outro", keys: "I"),
              when: { $0.skippableSegment != nil }) { model, _ in model.skipCurrentSegment() },
        dismissal(.intro),
        dismissal(.outro),
        entry("previous-frame", "Previous Frame", .playback, ["comma"], Help(title: "Previous / next frame", keys: ", / ."),
              when: hasMedia) { model, _ in model.stepFrame(backward: true) },
        entry("next-frame", "Next Frame", .playback, ["period"], when: hasMedia) { model, _ in model.stepFrame(backward: false) },
        entry("previous-chapter", "Previous Chapter", .playback, ["<Alt>Left"],
              Help(title: "Previous / next chapter", keys: "Alt+← / Alt+→"), when: { $0.hasChapters }) { model, _ in
            model.navigateChapter(-1)
        },
        entry("next-chapter", "Next Chapter", .playback, ["<Alt>Right"], when: { $0.hasChapters }) { model, _ in
            model.navigateChapter(1)
        },

        entry("open", "Open…", .files, ["<Control>o"], Help(title: "Open media", keys: "Ctrl+O")) { model, _ in model.openPanel() },
        entry("history", "Playback History", .files, ["<Control><Shift>h"], Help(title: "Playback history", keys: "Ctrl+Shift+H"),
              when: hasMedia) { model, _ in model.showHistory() },
        entry("episodes", "Episodes", .files, ["<Control>e"], Help(title: "Episodes", keys: "Ctrl+E"),
              when: hasMedia) { model, _ in model.showEpisodes.toggle() },
        entry("previous-file", "Previous File", .files, ["p", "F7"], Help(title: "Previous / next file", keys: "P / N, F7 / F9"),
              when: hasMedia) { model, _ in model.navigateFolder(-1) },
        entry("next-file", "Next File", .files, ["n", "F9"], when: hasMedia) { model, _ in model.navigateFolder(1) },
        entry("show-in-files", "Show in Files", .files, ["<Control>r"], Help(title: "Show in Files", keys: "Ctrl+R"),
              when: hasMedia) { model, _ in
            if let media = model.media { model.environment.revealer.reveal([media]) }
        },
        entry("close-window", "Close Window", .files, ["<Control>w"], Help(title: "Close window", keys: "Ctrl+W")) { _, window in
            window.closeWindow()
        },

        entry("add-bookmark", "Bookmark Current Time", .bookmarks, ["b"], Help(title: "Bookmark current time", keys: "B"),
              when: { $0.loaded }) { model, _ in model.addBookmark() },
        entry("bookmark-time", "Bookmark a Time…", .bookmarks, ["<Control>b"], Help(title: "Bookmark a time", keys: "Ctrl+B"),
              when: { $0.canBookmark }) { model, _ in model.showBookmarkTime = true },
        entry("remove-bookmark", "Remove Bookmark", .bookmarks, ["<Shift>b"], Help(title: "Remove nearest bookmark", keys: "Shift+B"),
              when: { $0.loaded }) { model, _ in model.removeBookmark() },
        entry("previous-bookmark", "Previous Bookmark", .bookmarks, ["<Shift>p"],
              Help(title: "Previous / next bookmark", keys: "Shift+P / Shift+N"), when: { $0.loaded }) { model, _ in
            model.navigateBookmark(-1)
        },
        entry("next-bookmark", "Next Bookmark", .bookmarks, ["<Shift>n"], when: { $0.loaded }) { model, _ in model.navigateBookmark(1) },
        entry("remove-all-bookmarks", "Remove All Bookmarks", .bookmarks, [], when: { $0.loaded && !$0.bookmarkList.isEmpty }) { model, _ in
            model.removeAllBookmarks()
        },
        entry("restore-bookmarks", "Restore Removed Bookmarks", .bookmarks, [], when: { $0.canRestoreBookmarks }) { model, _ in
            model.restoreRemovedBookmarks()
        },

        entry("next-audio", "Next Audio Track", .audioAndSubtitles, ["a"], Help(title: "Next audio track", keys: "A"),
              when: hasMedia) { model, _ in model.cycleAudio() },
        entry("next-subtitle", "Next Subtitle Track", .audioAndSubtitles, ["s"], Help(title: "Next subtitle track / off", keys: "S"),
              when: hasMedia) { model, _ in model.cycleSubtitle() },
        entry("open-subtitles", "Open Subtitles…", .audioAndSubtitles, ["<Control><Shift>o"],
              Help(title: "Open subtitle file", keys: "Ctrl+Shift+O"), when: hasMedia) { model, _ in model.openPanel(subtitles: true) },
        entry("subtitle-timing", "Subtitle Timing", .audioAndSubtitles, ["<Control><Alt>s"],
              Help(title: "Subtitle timing", keys: "Ctrl+Alt+S"), when: hasMedia) { model, _ in model.showSubtitles.toggle() },
        entry("visual-subtitle-sync", "Visual Subtitle Sync", .audioAndSubtitles, ["<Control>s"],
              Help(title: "Visual subtitle sync", keys: "Ctrl+S"), when: hasMedia) { model, _ in model.showVisualSubtitleSync.toggle() },
        entry("subtitles-earlier", "Subtitles Earlier", .audioAndSubtitles, ["bracketleft"],
              Help(title: "Subtitles earlier / later", keys: "[ / ]"), when: hasMedia) { model, _ in model.nudge(-0.1) },
        entry("subtitles-later", "Subtitles Later", .audioAndSubtitles, ["bracketright"], when: hasMedia) { model, _ in model.nudge(0.1) },
        entry("audio-earlier", "Audio Earlier", .audioAndSubtitles, ["braceleft"],
              Help(title: "Audio earlier / later", keys: "Shift+[ / Shift+]"), when: hasMedia) { model, _ in model.nudgeAudio(-0.1) },
        entry("audio-later", "Audio Later", .audioAndSubtitles, ["braceright"], when: hasMedia) { model, _ in model.nudgeAudio(0.1) },

        entry("mark-clip-start", "Mark Clip Start", .clip, ["<Alt>bracketleft"],
              Help(title: "Mark clip start / end", keys: "Alt+[ / Alt+]"), when: { $0.canExportClip }) { model, _ in model.markClipStart() },
        entry("mark-clip-end", "Mark Clip End", .clip, ["<Alt>bracketright"], when: { $0.canExportClip }) { model, _ in model.markClipEnd() },
        entry("export-clip", "Export Clip\u{2026}", .clip, ["<Control><Alt>e"], Help(title: "Export clip", keys: "Ctrl+Alt+E"),
              when: { $0.showClipExport || $0.canExportClip || $0.clipExporter.running }) { model, _ in model.openClipExport() },
        entry("clip-between-bookmarks", "Export Clip Between Bookmarks\u{2026}", .clip, [],
              when: { $0.bookmarkClipRange != nil && !$0.showClipExport && !$0.clipExporter.running }) { model, _ in
            model.clipBetweenBookmarks()
        },

        entry("fullscreen", "Toggle Fullscreen", .windowAndApp, ["<Control>f", "f", "F11"],
              Help(title: "Toggle fullscreen", keys: "Ctrl+F, F, F11"), when: { $0.media != nil || $0.isFullscreen }) { _, window in
            window.toggleFullscreen()
        },
        entry("exit-fullscreen", "Exit Fullscreen", .windowAndApp, ["Escape"], Help(title: "Exit fullscreen", keys: "Esc"),
              when: { $0.isFullscreen }) { _, window in window.exitFullscreen() },
        entry("settings", "Settings\u{2026}", .windowAndApp, ["<Control>comma"],
              Help(title: "Settings", keys: "Ctrl+,")) { _, window in window.showSettings() },
        entry("shortcuts", "Keyboard Shortcuts", .windowAndApp, ["<Control>slash", "<Control>question", "F1"],
              Help(title: "Keyboard shortcuts", keys: "Ctrl+/, Ctrl+?, F1")) { _, window in window.showShortcuts() },
        entry("quit", "Quit", .windowAndApp, ["<Control>q"], Help(title: "Quit", keys: "Ctrl+Q")) { _, window in window.quit() }
    ]
}
