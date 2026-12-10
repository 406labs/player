import AppKit
import SwiftUI
import PlayerCore
import MediaPlayer
import IOKit.pwr_mgt
import PlayerEngine
import PlayerPresentation

@main
enum PlayerApp {
    static func main() {
        LegacyIdentityMigration.run()
        let app = NSApplication.shared
        let delegate = AppDelegate()
        app.delegate = delegate
        app.setActivationPolicy(CommandLine.arguments.contains("--smoke-test") && CommandLine.arguments.contains("--headless") ? .prohibited : .regular)
        withExtendedLifetime(delegate) { app.run() }
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate, NSMenuDelegate, NSMenuItemValidation {
    private var model: PlayerModel!
    private var window: NSWindow!
    private var preferencesWindow: SettingsWindow?
    private var aboutWindow: NSWindow?
    @MainActor private lazy var updates = PlayerUpdate()
    private var chapterMenu: NSMenu?
    private var bookmarkMenu: NSMenu?
    private var keyMonitor: Any?
    private var mediaRemote: MediaRemoteController?
    private var playbackPower: PlaybackPowerController?
    private var playbackTitlebar: PlaybackTitlebar?
    private var fullscreenControls: FullscreenControls?
    private var hiddenRenderTimer: Timer?
    private var pendingFiles: [URL] = []
    private var terminating = false
    private var fullscreenTransition = false
    private var pictureInPicture: PictureInPictureController?
    private var enterPictureInPictureAfterFullscreen = false

    func applicationDidFinishLaunching(_ notification: Notification) {
        do {
            let testing = CommandLine.arguments.contains("--smoke-test")
            let historyFile = testing ? ProcessInfo.processInfo.environment["PLAYER_HISTORY_FILE"].map { URL(fileURLWithPath: $0) } : nil
            model = try PlayerModel(metadataEnabled: !testing, historyFile: historyFile)
        }
        catch {
            NSAlert(error: error).runModal(); NSApp.terminate(nil); return
        }
        PlayerPreferences.shared.updateAppIcon()
        model.onOpenOpenSubtitlesSettings = { [weak self] in
            self?.openPreferences(page: .openSubtitles)
        }
        mediaRemote = MediaRemoteController(model: model, publishesToSystem: !CommandLine.arguments.contains("--smoke-test"))
        if !CommandLine.arguments.contains("--smoke-test") || CommandLine.arguments.contains("--sleep-test") {
            let power = PlaybackPowerController()
            model.environment.displaySleep = power
            playbackPower = power
        }
        window = PlayerWindow(contentRect: NSRect(x: 0, y: 0, width: 1120, height: 740),
            styleMask: [.titled, .closable, .miniaturizable, .resizable], backing: .buffered, defer: false)
        window.title = "Player"
        window.titleVisibility = .hidden
        window.titlebarAppearsTransparent = true
        window.backgroundColor = NSColor(PlayerPreferences.shared.surface)
        window.appearance = PlayerPreferences.shared.nativeAppearance
        window.acceptsMouseMovedEvents = true
        window.minSize = NSSize(width: 800, height: 540)
        let content = NSHostingView(rootView: ContentView(model: model))
        // Pane reveal measurements must not continuously raise the native
        // window's minimum size. Player owns that limit above.
        content.sizingOptions = []
        window.contentView = content
        window.delegate = self; window.isReleasedWhenClosed = false
        playbackTitlebar = PlaybackTitlebar(model: model, window: window)
        pictureInPicture = PictureInPictureController(model: model, window: window)
        model.onTogglePictureInPicture = { [weak self] in self?.togglePictureInPicture() }
        let hiddenTest = CommandLine.arguments.contains("--smoke-test") && CommandLine.arguments.contains("--headless")
        if !CommandLine.arguments.contains("--smoke-test") {
            fullscreenControls = FullscreenControls(model: model, window: window)
        }
        installMenu(); installKeys()
        if hiddenTest {
            window.contentView?.layoutSubtreeIfNeeded()
            // Functional smoke tests force draws for deterministic pixel checks.
            // Rendering/energy tests use the normal AppKit layer display cycle;
            // forcing extra draws would distort their playback measurements.
            let timer = Timer(timeInterval: 1.0 / 30, repeats: true) { [weak self] timer in
                guard let self else { return }
                if CommandLine.arguments.contains("--energy-benchmark") || CommandLine.arguments.contains("--render-test") {
                    timer.invalidate(); return
                }
                if CommandLine.arguments.contains("--energy-paused"), self.model.loaded, self.model.paused {
                    timer.invalidate(); return
                }
                self.window.contentView?.layoutSubtreeIfNeeded()
                if let video = self.findVideo(in: self.window.contentView) ?? self.pictureInPicture?.video { video.draw(video.bounds) }
            }
            hiddenRenderTimer = timer
            RunLoop.main.add(timer, forMode: .common)
        } else {
            window.center(); window.makeKeyAndOrderFront(nil)
            NSApp.activate(ignoringOtherApps: true)
        }
        let files = pendingFiles + CommandLine.arguments.dropFirst().filter { !$0.hasPrefix("-") }.map { URL(fileURLWithPath: $0) }
        if let first = files.first { model.open(first) }
        if CommandLine.arguments.contains("--smoke-test") {
            if CommandLine.arguments.contains("--energy-benchmark") { runEnergyBenchmark(model: model, window: window) }
            else if CommandLine.arguments.contains("--render-test") { runRenderSmokeTest(model: model, window: window) }
            else if CommandLine.arguments.contains("--energy-behavior-test") { runEnergyBehaviorSmokeTest(model: model) }
            else if CommandLine.arguments.contains("--intro-test") { runIntroSmokeTest(model: model, window: window) }
            else if CommandLine.arguments.contains("--track-preferences-test") { runTrackPreferencesSmokeTest(model: model) }
            else if CommandLine.arguments.contains("--clip-export-test") { runClipExportSmokeTest(model: model, window: window) }
            else if CommandLine.arguments.contains("--episodes-test") { runEpisodeSidebarSmokeTest(model: model, window: window) }
            else if CommandLine.arguments.contains("--visual-sync-test") { runVisualSubtitleSyncSmokeTest(model: model, window: window) }
            else if CommandLine.arguments.contains("--fullscreen-controls-test") { runFullscreenControlsSmokeTest() }
            else if CommandLine.arguments.contains("--fullscreen-history-test") { runFullscreenHistorySmokeTest(model: model, window: window) }
            else if CommandLine.arguments.contains("--sleep-test") { runSleepSmokeTest() }
            else if CommandLine.arguments.contains("--media-keys-test") { runMediaKeysSmokeTest() }
            else if CommandLine.arguments.contains("--completion-test") { runCompletionSmokeTest() }
            else if CommandLine.arguments.contains("--pip-test") { runPictureInPictureSmokeTest() }
            else if CommandLine.arguments.contains("--preview-test") { runPreviewSmokeTest() }
            else if CommandLine.arguments.contains("--next-file-keys-test") { runNextFileKeysSmokeTest() }
            else if CommandLine.arguments.contains("--next-file-test") { runNextFileSmokeTest() }
            else if CommandLine.arguments.contains("--features-test") { runFeaturesSmokeTest() }
            else if CommandLine.arguments.contains("--bookmarks-test") { runBookmarksSmokeTest() }
            else if CommandLine.arguments.contains("--online-subtitles-test") { runOnlineSubtitlesSmokeTest(model: model) }
            else if CommandLine.arguments.contains("--preferences-test") { runPreferencesSmokeTest() }
            else if CommandLine.arguments.contains("--seek-test") { runSeekSmokeTest() }
            else if CommandLine.arguments.contains("--transcript-test") { runTranscriptSmokeTest() }
            else if CommandLine.arguments.contains("--episode-order-test") { runEpisodeOrderSmokeTest(model: model, window: window) }
            else if CommandLine.arguments.contains("--history-test") { runHistorySmokeTest(relaunch: false) }
            else if CommandLine.arguments.contains("--history-relaunch-test") { runHistorySmokeTest(relaunch: true) }
            else if CommandLine.arguments.contains("--sync-test") { runSyncSmokeTest() }
            else if CommandLine.arguments.contains("--folder-test") { runFolderSmokeTest() }
            else if CommandLine.arguments.contains("--interaction-test") { runInteractionSmokeTest() }
            else { runSmokeTest() }
        }
    }

    func application(_ sender: NSApplication, open urls: [URL]) {
        if model == nil { pendingFiles = urls }
        else if let url = urls.first { window.makeKeyAndOrderFront(nil); model.open(url) }
    }
    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        window?.makeKeyAndOrderFront(nil); return true
    }
    func windowShouldClose(_ sender: NSWindow) -> Bool { NSApp.terminate(nil); return false }
    func windowWillUseStandardFrame(_ window: NSWindow, defaultFrame newFrame: NSRect) -> NSRect {
        window.screen?.visibleFrame ?? newFrame
    }
    func windowWillEnterFullScreen(_ notification: Notification) {
        pictureInPicture?.stop(activateMain: false)
        fullscreenTransition = true
        window.makeFirstResponder(nil)
        model.isFullscreen = true
    }
    func windowDidEnterFullScreen(_ notification: Notification) { fullscreenTransition = false }
    func windowWillExitFullScreen(_ notification: Notification) { fullscreenTransition = true }
    func windowDidExitFullScreen(_ notification: Notification) {
        fullscreenTransition = false; model.isFullscreen = false
        if enterPictureInPictureAfterFullscreen {
            enterPictureInPictureAfterFullscreen = false
            pictureInPicture?.start()
        }
    }
    func windowDidFailToEnterFullScreen(_ window: NSWindow) {
        fullscreenTransition = false; model.isFullscreen = false
    }
    func windowDidFailToExitFullScreen(_ window: NSWindow) {
        fullscreenTransition = false; model.isFullscreen = true
        enterPictureInPictureAfterFullscreen = false
    }
    func window(_ window: NSWindow, willUseFullScreenPresentationOptions proposedOptions: NSApplication.PresentationOptions) -> NSApplication.PresentationOptions {
        proposedOptions.subtracting([.hideMenuBar, .hideDock]).union([.autoHideToolbar, .autoHideMenuBar, .autoHideDock])
    }
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        guard model != nil else { return .terminateNow }
        if terminating { return .terminateLater }
        terminating = true
        updates.discard()
        mediaRemote?.stop()
        playbackPower?.stop()
        fullscreenControls?.stop()
        pictureInPicture?.stop(activateMain: false, restoreMain: false)
        hiddenRenderTimer?.invalidate()
        model.shutdown { sender.reply(toApplicationShouldTerminate: true) }
        return .terminateLater
    }

    private func installMenu() {
        let menu = NSMenu()
        let appMenu = NSMenu(); let appItem = NSMenuItem(); appItem.submenu = appMenu; menu.addItem(appItem)
        appMenu.addItem(withTitle: "About Player", action: #selector(about), keyEquivalent: "").target = self
        appMenu.addItem(withTitle: "Check for Updates…", action: #selector(checkForUpdates), keyEquivalent: "").target = self
        appMenu.addItem(.separator())
        appMenu.addItem(withTitle: "Settings…", action: #selector(showPreferences), keyEquivalent: ",").target = self
        appMenu.addItem(.separator())
        appMenu.addItem(withTitle: "Hide Player", action: #selector(NSApplication.hide(_:)), keyEquivalent: "h")
        appMenu.addItem(withTitle: "Quit Player", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        let file = NSMenu(title: "File"); let fileItem = NSMenuItem(title: "File", action: nil, keyEquivalent: "")
        fileItem.submenu = file; menu.addItem(fileItem)
        file.addItem(withTitle: "Open…", action: #selector(openFile), keyEquivalent: "o").target = self
        let subtitle = file.addItem(withTitle: "Open Subtitles…", action: #selector(openSubtitles), keyEquivalent: "O"); subtitle.target = self
        file.addItem(withTitle: "Find Subtitles Online…", action: #selector(findSubtitlesOnline), keyEquivalent: "").target = self
        file.addItem(withTitle: "Show in Finder", action: #selector(revealFile), keyEquivalent: "r").target = self
        let exportClip = file.addItem(withTitle: "Export Clip…", action: #selector(exportClip), keyEquivalent: "e")
        exportClip.target = self; exportClip.keyEquivalentModifierMask = [.command, .option]
        file.addItem(withTitle: "Export Clip Between Bookmarks…", action: #selector(clipBetweenBookmarks), keyEquivalent: "").target = self
        file.addItem(.separator())
        file.addItem(withTitle: "Close Window", action: #selector(NSWindow.performClose(_:)), keyEquivalent: "w")
        let edit = NSMenu(title: "Edit"); let editItem = NSMenuItem(title: "Edit", action: nil, keyEquivalent: "")
        editItem.submenu = edit; menu.addItem(editItem)
        edit.addItem(withTitle: "Cut", action: #selector(NSText.cut(_:)), keyEquivalent: "x")
        edit.addItem(withTitle: "Copy", action: #selector(NSText.copy(_:)), keyEquivalent: "c")
        edit.addItem(withTitle: "Paste", action: #selector(NSText.paste(_:)), keyEquivalent: "v")
        edit.addItem(withTitle: "Select All", action: #selector(NSText.selectAll(_:)), keyEquivalent: "a")
        let playback = NSMenu(title: "Playback")
        let playbackItem = NSMenuItem(title: "Playback", action: nil, keyEquivalent: "")
        playbackItem.submenu = playback; menu.addItem(playbackItem)
        playback.addItem(withTitle: "Jump to Time…", action: #selector(jumpToTime), keyEquivalent: "j").target = self
        let clipStart = playback.addItem(withTitle: "Mark Clip Start", action: #selector(markClipStart), keyEquivalent: "[")
        clipStart.target = self; clipStart.keyEquivalentModifierMask = [.option]
        let clipEnd = playback.addItem(withTitle: "Mark Clip End", action: #selector(markClipEnd), keyEquivalent: "]")
        clipEnd.target = self; clipEnd.keyEquivalentModifierMask = [.option]
        let skipSegment = playback.addItem(withTitle: "Skip Intro or Outro", action: #selector(skipCurrentSegment), keyEquivalent: "i")
        skipSegment.target = self; skipSegment.keyEquivalentModifierMask = []
        playback.addItem(withTitle: "Dismiss Intro", action: #selector(toggleIntroDismissal), keyEquivalent: "").target = self
        playback.addItem(withTitle: "Dismiss Outro", action: #selector(toggleOutroDismissal), keyEquivalent: "").target = self
        let bookmark = playback.addItem(withTitle: "Bookmark Current Time", action: #selector(addBookmark), keyEquivalent: "b")
        bookmark.target = self; bookmark.keyEquivalentModifierMask = []
        playback.addItem(withTitle: "Bookmark a Time…", action: #selector(bookmarkTime), keyEquivalent: "b").target = self
        let removeBookmark = playback.addItem(withTitle: "Remove Bookmark", action: #selector(removeBookmark), keyEquivalent: "b")
        removeBookmark.target = self; removeBookmark.keyEquivalentModifierMask = [.shift]
        let previousBookmark = playback.addItem(withTitle: "Previous Bookmark", action: #selector(previousBookmark), keyEquivalent: "p")
        previousBookmark.target = self; previousBookmark.keyEquivalentModifierMask = [.shift]
        let nextBookmark = playback.addItem(withTitle: "Next Bookmark", action: #selector(nextBookmark), keyEquivalent: "n")
        nextBookmark.target = self; nextBookmark.keyEquivalentModifierMask = [.shift]
        let bookmarks = NSMenu(title: "Bookmarks"); bookmarks.delegate = self; bookmarkMenu = bookmarks
        let bookmarksItem = NSMenuItem(title: "Bookmarks", action: nil, keyEquivalent: ""); bookmarksItem.submenu = bookmarks; playback.addItem(bookmarksItem)
        playback.addItem(.separator())
        let backFrame = playback.addItem(withTitle: "Previous Frame", action: #selector(previousFrame), keyEquivalent: ",")
        backFrame.target = self; backFrame.keyEquivalentModifierMask = []
        let nextFrame = playback.addItem(withTitle: "Next Frame", action: #selector(nextFrame), keyEquivalent: ".")
        nextFrame.target = self; nextFrame.keyEquivalentModifierMask = []
        playback.addItem(.separator())
        let previousChapter = playback.addItem(withTitle: "Previous Chapter", action: #selector(previousChapter), keyEquivalent: "\u{f702}")
        previousChapter.target = self; previousChapter.keyEquivalentModifierMask = [.option]
        let nextChapter = playback.addItem(withTitle: "Next Chapter", action: #selector(nextChapter), keyEquivalent: "\u{f703}")
        nextChapter.target = self; nextChapter.keyEquivalentModifierMask = [.option]
        let chapters = NSMenu(title: "Chapters"); chapters.delegate = self; chapterMenu = chapters
        let chaptersItem = NSMenuItem(title: "Chapters", action: nil, keyEquivalent: ""); chaptersItem.submenu = chapters; playback.addItem(chaptersItem)
        playback.addItem(.separator())
        let nextFileMenu = NSMenu(title: "When a File Finishes")
        let nextFileItem = playback.addItem(withTitle: "When a File Finishes", action: nil, keyEquivalent: "")
        nextFileItem.submenu = nextFileMenu
        for behavior in NextFileBehavior.allCases {
            let item = nextFileMenu.addItem(withTitle: behavior.title, action: #selector(selectNextFileBehavior(_:)), keyEquivalent: "")
            item.target = self; item.representedObject = behavior.rawValue
        }
        let view = NSMenu(title: "View"); let viewItem = NSMenuItem(title: "View", action: nil, keyEquivalent: "")
        viewItem.submenu = view; menu.addItem(viewItem)
        let history = view.addItem(withTitle: "Playback History", action: #selector(showHistory), keyEquivalent: "H")
        history.target = self; history.keyEquivalentModifierMask = [.command, .shift]
        let episodes = view.addItem(withTitle: "Episodes", action: #selector(toggleEpisodes), keyEquivalent: "e")
        episodes.target = self; episodes.keyEquivalentModifierMask = [.command]
        let subtitleTiming = view.addItem(withTitle: "Subtitle Timing", action: #selector(toggleSubtitles), keyEquivalent: "s")
        subtitleTiming.target = self; subtitleTiming.keyEquivalentModifierMask = [.command, .option]
        view.addItem(withTitle: "Visual Subtitle Sync", action: #selector(toggleVisualSubtitleSync), keyEquivalent: "s").target = self
        let full = view.addItem(withTitle: "Toggle Full Screen", action: #selector(fullscreen), keyEquivalent: "f")
        full.target = self; full.keyEquivalentModifierMask = [.command]
        let pip = view.addItem(withTitle: "Picture in Picture", action: #selector(togglePictureInPicture), keyEquivalent: "p")
        pip.target = self; pip.keyEquivalentModifierMask = [.command, .option]
        // Register the native Window menu so AppKit installs its Move & Resize
        // commands and Control-Fn shortcuts on supported macOS versions.
        let windows = NSMenu(title: "Window")
        let windowsItem = NSMenuItem(title: "Window", action: nil, keyEquivalent: "")
        windowsItem.submenu = windows; menu.addItem(windowsItem)
        windows.addItem(withTitle: "Minimize", action: #selector(NSWindow.performMiniaturize(_:)), keyEquivalent: "m")
        windows.addItem(withTitle: "Zoom", action: #selector(NSWindow.performZoom(_:)), keyEquivalent: "")
        windows.addItem(.separator())
        windows.addItem(withTitle: "Bring All to Front", action: #selector(NSApplication.arrangeInFront(_:)), keyEquivalent: "")
        let help = NSMenu(title: "Help")
        let helpItem = NSMenuItem(title: "Help", action: nil, keyEquivalent: "")
        helpItem.submenu = help; menu.addItem(helpItem)
        help.addItem(withTitle: "Keyboard Shortcuts…", action: #selector(toggleShortcuts), keyEquivalent: "/").target = self
        NSApp.mainMenu = menu
        NSApp.windowsMenu = windows
    }
    private func handleNextFilePromptKey(_ event: NSEvent, sheet: NSWindow?) -> Bool {
        // The completion sheet owns keyboard focus, but file navigation
        // should still work while the user decides what to play next.
        guard model.nextFilePrompt != nil, let sheet, let eventWindow = event.window,
              eventWindow === sheet || eventWindow === window,
              sheet.attachedSheet == nil,
              !(eventWindow.firstResponder is NSTextView),
              event.modifierFlags.intersection([.command, .control, .option, .shift]).isEmpty,
              event.keyCode == 45 || event.keyCode == 35 else { return false }
        if !event.isARepeat { model.navigateFolder(event.keyCode == 45 ? 1 : -1) }
        return true
    }

    private func installKeys() {
        keyMonitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { [weak self] event in
            guard let self, let eventWindow = event.window else { return event }
            if self.handleNextFilePromptKey(event, sheet: self.window.attachedSheet) { return nil }
            guard eventWindow === self.window || eventWindow === self.pictureInPicture?.window,
                  event.window?.attachedSheet == nil else { return event }
            if self.model.showClipExport, let timeline = event.window?.firstResponder as? ClipRangeCanvas,
               [123, 124].contains(event.keyCode), event.modifierFlags.intersection([.command, .control, .option]).isEmpty {
                timeline.keyDown(with: event); return nil
            }
            if self.model.showClipExport, event.keyCode == 53, !(event.window?.firstResponder is NSTextView) {
                self.model.showClipExport = false; return nil
            }
            if self.model.showVisualSubtitleSync, let timeline = event.window?.firstResponder as? SubtitleTimelineCanvas,
               [123, 124].contains(event.keyCode) || (event.keyCode == 53 && timeline.isDragging),
               event.modifierFlags.intersection([.control, .option]).isEmpty {
                timeline.keyDown(with: event); return nil
            }
            if event.keyCode == 53 && event.window === self.pictureInPicture?.window {
                self.pictureInPicture?.stop(); return nil
            }
            if event.keyCode == 53 && (self.model.isFullscreen || self.window.styleMask.contains(.fullScreen)) {
                if !self.fullscreenTransition { self.fullscreen() }
                return nil
            }
            if event.keyCode == 3 && event.modifierFlags.intersection([.command, .control, .option, .shift]) == [.command, .control] {
                self.fullscreen(); return nil
            }
            guard !(event.window?.firstResponder is NSTextView),
                  event.modifierFlags.intersection([.command, .control, .option]).isEmpty else { return event }
            switch event.keyCode {
            case 0: self.model.cycleAudio()
            case 1: self.model.cycleSubtitle()
            case 11:
                if event.isARepeat { break }
                if event.modifierFlags.contains(.shift) { self.model.removeBookmark() }
                else { self.model.addBookmark() }
            case 34: self.model.skipCurrentSegment()
            case 45:
                if event.modifierFlags.contains(.shift) { self.model.navigateBookmark(1) }
                else { self.model.navigateFolder(1) }
            case 35:
                if event.modifierFlags.contains(.shift) { self.model.navigateBookmark(-1) }
                else { self.model.navigateFolder(-1) }
            case 49: self.model.togglePause()
            case 100: if !event.isARepeat { self.model.togglePause() }
            case 98: if !event.isARepeat { self.model.navigateFolder(-1) }
            case 101: if !event.isARepeat { self.model.navigateFolder(1) }
            case 123: self.model.skip(event.modifierFlags.contains(.shift) ? -5 : -10)
            case 124: self.model.skip(event.modifierFlags.contains(.shift) ? 5 : 10)
            case 126: self.model.volume = min(100, self.model.volume + 5)
            case 125: self.model.volume = max(0, self.model.volume - 5)
            case 33:
                if event.modifierFlags.contains(.shift) { self.model.nudgeAudio(-0.1) }
                else { self.model.nudge(-0.1) }
            case 30:
                if event.modifierFlags.contains(.shift) { self.model.nudgeAudio(0.1) }
                else { self.model.nudge(0.1) }
            case 46: self.model.toggleMute()
            case 3: self.fullscreen()
            default: return event
            }
            return nil
        }
    }
    func menuNeedsUpdate(_ menu: NSMenu) {
        if menu === bookmarkMenu { updateBookmarkMenu(menu); return }
        guard menu === chapterMenu else { return }
        menu.removeAllItems()
        if model.chapters.isEmpty { let item = menu.addItem(withTitle: "No chapters", action: nil, keyEquivalent: ""); item.isEnabled = false }
        let current = model.chapters.last(where: { $0.time <= model.position })?.id
        for chapter in model.chapters {
            let item = menu.addItem(withTitle: "\(clockTime(chapter.time))  \(chapter.title)", action: #selector(selectChapter(_:)), keyEquivalent: "")
            item.target = self; item.tag = chapter.id; item.state = chapter.id == current ? .on : .off
        }
    }
    private func updateBookmarkMenu(_ menu: NSMenu) {
        menu.removeAllItems()
        let items = model.bookmarkList.items
        if items.isEmpty { menu.addItem(withTitle: "No bookmarks", action: nil, keyEquivalent: "").isEnabled = false }
        let current = items.last(where: { $0.time <= model.position + BookmarkList.tolerance })?.time
        for bookmark in items {
            let item = menu.addItem(withTitle: model.bookmarkTitle(bookmark), action: #selector(selectBookmark(_:)), keyEquivalent: "")
            item.target = self; item.representedObject = bookmark.time; item.state = bookmark.time == current ? .on : .off
        }
        menu.addItem(.separator())
        menu.addItem(withTitle: "Remove All Bookmarks", action: #selector(removeAllBookmarks), keyEquivalent: "").target = self
        let removed = model.removedBookmarks.count
        menu.addItem(withTitle: removed > 1 ? "Restore \(removed) Removed Bookmarks" : "Restore Removed Bookmark",
                     action: #selector(restoreBookmarks), keyEquivalent: "").target = self
    }
    func validateMenuItem(_ item: NSMenuItem) -> Bool {
        switch item.action {
        case #selector(toggleEpisodes):
            item.state = model.showEpisodes ? .on : .off
            return model.media != nil
        case #selector(toggleVisualSubtitleSync):
            item.state = model.showVisualSubtitleSync ? .on : .off
            return model.media != nil
        case #selector(togglePictureInPicture):
            item.state = model.isPictureInPicture ? .on : .off
            return !fullscreenTransition && (model.isPictureInPicture || model.canPictureInPicture)
        case #selector(toggleShortcuts): return window.attachedSheet == nil || model.showShortcuts
        case #selector(selectNextFileBehavior(_:)):
            item.state = item.representedObject as? String == PlayerPreferences.shared.nextFileBehavior.rawValue ? .on : .off
            return true
        case #selector(previousChapter), #selector(nextChapter), #selector(selectChapter(_:)): return model.media != nil && !model.chapters.isEmpty
        case #selector(previousFrame), #selector(nextFrame): return model.media != nil && !(NSApp.keyWindow?.firstResponder is NSTextView)
        case #selector(jumpToTime): return model.media != nil && model.duration > 0
        case #selector(exportClip): return (model.showClipExport || model.canExportClip || model.clipExporter.running) && window.attachedSheet == nil
        case #selector(markClipStart), #selector(markClipEnd):
            return model.canExportClip && window.attachedSheet == nil && !(NSApp.keyWindow?.firstResponder is NSTextView)
        case #selector(skipCurrentSegment): return model.skippableSegment != nil && window.attachedSheet == nil && !(NSApp.keyWindow?.firstResponder is NSTextView)
        case #selector(toggleIntroDismissal):
            item.title = model.introDismissed ? "Restore Intro Detection" : "Dismiss Intro"
            return model.loaded && (model.introDismissed || model.playbackIntro != nil)
        case #selector(toggleOutroDismissal):
            item.title = model.outroDismissed ? "Restore Outro Detection" : "Dismiss Outro"
            return model.loaded && (model.outroDismissed || model.playbackOutro != nil)
        case #selector(addBookmark), #selector(removeBookmark), #selector(previousBookmark), #selector(nextBookmark):
            // These are bare letters: never take them from a text field, even before a window is key.
            return model.loaded && window.attachedSheet == nil && !((NSApp.keyWindow ?? window).firstResponder is NSTextView)
        case #selector(selectBookmark(_:)): return model.loaded && window.attachedSheet == nil
        case #selector(removeAllBookmarks): return model.loaded && !model.bookmarkList.isEmpty && window.attachedSheet == nil
        case #selector(restoreBookmarks): return model.loaded && !model.removedBookmarks.isEmpty && window.attachedSheet == nil
        case #selector(clipBetweenBookmarks):
            return model.bookmarkClipRange != nil && !model.showClipExport && !model.clipExporter.running && window.attachedSheet == nil
        case #selector(bookmarkTime): return model.loaded && model.duration > 0 && window.attachedSheet == nil
        default: return true
        }
    }
    @objc private func toggleShortcuts() {
        if !model.showShortcuts, !CommandLine.arguments.contains("--headless") { window.makeKeyAndOrderFront(nil) }
        model.showShortcuts.toggle()
    }
    @objc private func jumpToTime() { model.showJumpToTime = true }
    @objc private func exportClip() { model.openClipExport() }
    @objc private func markClipStart() { model.markClipStart() }
    @objc private func markClipEnd() { model.markClipEnd() }
    @objc private func skipCurrentSegment() { model.skipCurrentSegment() }
    @objc private func toggleOutroDismissal() {
        if model.outroDismissed { model.detectOutro(reset: true) }
        else { model.dismissOutro() }
    }
    @objc private func toggleIntroDismissal() {
        if model.introDismissed { model.detectIntro(reset: true) }
        else { model.dismissIntro() }
    }
    @objc private func addBookmark() { model.addBookmark() }
    @objc private func bookmarkTime() {
        if model.isPictureInPicture { pictureInPicture?.stop() }
        model.showBookmarkTime = true
    }
    @objc private func removeBookmark() { model.removeBookmark() }
    @objc private func selectBookmark(_ item: NSMenuItem) { (item.representedObject as? Double).map(model.jumpToBookmark) }
    @objc private func removeAllBookmarks() { model.removeAllBookmarks() }
    @objc private func restoreBookmarks() { model.restoreRemovedBookmarks() }
    @objc private func clipBetweenBookmarks() { model.clipBetweenBookmarks() }
    @objc private func previousBookmark() { model.navigateBookmark(-1) }
    @objc private func nextBookmark() { model.navigateBookmark(1) }
    @objc private func previousFrame() { model.stepFrame(backward: true) }
    @objc private func nextFrame() { model.stepFrame(backward: false) }
    @objc private func previousChapter() { model.navigateChapter(-1) }
    @objc private func nextChapter() { model.navigateChapter(1) }
    @objc private func selectChapter(_ sender: NSMenuItem) {
        if let chapter = model.chapters.first(where: { $0.id == sender.tag }) { model.seek(chapter.time); model.save() }
    }
    @objc private func selectNextFileBehavior(_ sender: NSMenuItem) {
        guard let raw = sender.representedObject as? String, let behavior = NextFileBehavior(rawValue: raw) else { return }
        PlayerPreferences.shared.nextFileBehavior = behavior
    }
    @objc private func togglePictureInPicture() {
        guard !fullscreenTransition else { return }
        if model.isPictureInPicture { pictureInPicture?.stop() }
        else if window.styleMask.contains(.fullScreen) {
            enterPictureInPictureAfterFullscreen = true
            window.toggleFullScreen(nil)
        } else { pictureInPicture?.start() }
    }

    @objc private func showPreferences() {
        openPreferences()
    }

    private func openPreferences(page: SettingsPage? = nil) {
        if preferencesWindow == nil {
            let panel = SettingsWindow(contentRect: NSRect(origin: .zero, size: PreferencesView.windowSize),
                                 styleMask: [.titled, .closable, .resizable], backing: .buffered, defer: false)
            panel.title = "Settings"
            panel.minSize = NSSize(width: PreferencesView.minimumWidth, height: 550)
            panel.isReleasedWhenClosed = false
            panel.contentView = NSHostingView(rootView: PreferencesView(page: page ?? .appearance, tabFocus: panel.tabFocus))
            panel.collectionBehavior = [.fullScreenAuxiliary]
            panel.center()
            preferencesWindow = panel
        } else if let page, let panel = preferencesWindow {
            panel.contentView = NSHostingView(rootView: PreferencesView(page: page, tabFocus: panel.tabFocus))
        }
        preferencesWindow?.appearance = PlayerPreferences.shared.nativeAppearance
        if !(CommandLine.arguments.contains("--smoke-test") && CommandLine.arguments.contains("--headless")) {
            if let panel = preferencesWindow {
                let opening = !panel.isVisible
                panel.makeKeyAndOrderFront(nil)
                if opening { panel.makeFirstResponder(nil) }
            }
        }
    }

    @objc private func openFile() { model.openPanel() }
    @objc private func openSubtitles() { model.openPanel(subtitles: true) }
    @objc private func findSubtitlesOnline() {
        guard model.loaded else { model.notice = "Open a video before searching for subtitles."; return }
        model.showOnlineSubtitles = true
    }
    @objc private func toggleSubtitles() { model.showSubtitles.toggle() }
    @objc private func toggleVisualSubtitleSync() { model.showVisualSubtitleSync.toggle() }
    @objc private func toggleEpisodes() { model.showEpisodes.toggle() }
    @objc private func showHistory() {
        pictureInPicture?.stop(activateMain: false)
        if !CommandLine.arguments.contains("--headless") { window.makeKeyAndOrderFront(nil) }
        model.showHistory()
    }
    @objc private func fullscreen() {
        pictureInPicture?.stop(activateMain: false)
        guard !fullscreenTransition else { return }
        window.toggleFullScreen(nil)
    }
    @objc private func revealFile() { if let url = model.media { NSWorkspace.shared.activateFileViewerSelecting([url]) } }
    @MainActor @objc private func about() {
        if aboutWindow == nil { aboutWindow = AboutPlayerView.makeWindow(updates: updates) }
        aboutWindow?.appearance = PlayerPreferences.shared.nativeAppearance
        aboutWindow?.makeKeyAndOrderFront(nil)
    }

    @MainActor @objc private func checkForUpdates() {
        about()
        updates.check()
    }

    private func runPreferencesSmokeTest() {
        Task { @MainActor in
            let name = SmokeDefaults.suite("preferences-test.\(UUID().uuidString)")
            let store = UserDefaults(suiteName: name)!
            defer { store.removePersistentDomain(forName: name) }
            let settings = PlayerPreferences(defaults: store)
            var checks = ["selectedDefaults": settings.controllerHeight == 48 && settings.skin == "Mineral"
                && settings.appearance == "Dark" && settings.previousNext]
            let aboutPanel = AboutPlayerView.makeWindow(updates: updates)
            aboutPanel.contentView?.layoutSubtreeIfNeeded()
            if let path = ProcessInfo.processInfo.environment["PLAYER_HEADLESS_LAYOUT_DIR"],
               let view = aboutPanel.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                view.cacheDisplay(in: view.bounds, to: bitmap)
                let folder = URL(fileURLWithPath: path, isDirectory: true)
                try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
                try? bitmap.representation(using: .png, properties: [:])?.write(to: folder.appendingPathComponent("about.png"))
            }
            checks["aboutShowsPackagedVersionAndBuild"] = updates.version != nil && updates.build != nil
            let aboutSize = aboutPanel.contentView?.bounds.size ?? .zero
            let required = NSHostingController(rootView: AboutPlayerView(updates: updates))
                .sizeThatFits(in: CGSize(width: aboutSize.width, height: 0))
            checks["aboutFitsOffscreen"] = aboutSize.width >= 440 && aboutSize.height >= required.height && !aboutPanel.isVisible
            let appMenu = NSApp.mainMenu?.items.first?.submenu
            checks["updateMenuTargetsAppDelegate"] = appMenu?.item(withTitle: "Check for Updates…")?.target === self
            checks.merge(await sharedSliderChecks()) { _, new in new }
            checks["finderDefaultsPreserveExistingBehavior"] = settings.finderTags && settings.finderComments
            checks["nextFileDefaultsToAsk"] = settings.nextFileBehavior == .ask
            checks["onlineHistoryArtworkDefaultsOff"] = !settings.onlineHistoryThumbnails
            settings.onlineHistoryThumbnails = true
            checks["onlineHistoryArtworkPersists"] = PlayerPreferences(defaults: store).onlineHistoryThumbnails
            checks["renderingDefaultsToEfficient"] = settings.videoRenderingQuality == .efficient
            for quality in VideoRenderingQuality.allCases {
                settings.videoRenderingQuality = quality
                checks["renderingQualityPersists-\(quality.rawValue)"] = PlayerPreferences(defaults: store).videoRenderingQuality == quality
            }
            for behavior in NextFileBehavior.allCases {
                settings.nextFileBehavior = behavior
                checks["nextFilePersists-\(behavior.rawValue)"] = PlayerPreferences(defaults: store).nextFileBehavior == behavior
            }
            settings.resetPlayback()
            checks["playbackResetPreservesTVmazeIntegration"] = PlayerPreferences(defaults: store).onlineHistoryThumbnails
            let tvmazeFlags: [(String, ReferenceWritableKeyPath<PlayerPreferences, Bool>)] = [
                ("highResolutionPosters", \.tvmazeHighResolutionPosters), ("episodeDetails", \.tvmazeEpisodeDetails),
                ("episodeStills", \.tvmazeEpisodeStills), ("seasonProgress", \.tvmazeSeasonProgress),
                ("missingEpisodes", \.tvmazeMissingEpisodes), ("seriesDetails", \.tvmazeSeriesDetails), ("cast", \.tvmazeCast),
                ("episodeOrder", \.tvmazeEpisodeOrder), ("subtitleSearch", \.tvmazeSubtitleSearch), ("alternateTitles", \.tvmazeAlternateTitles)]
            let fresh = PlayerPreferences(defaults: UserDefaults(suiteName: name + ".fresh")!)
            defer { UserDefaults(suiteName: name + ".fresh")?.removePersistentDomain(forName: name + ".fresh") }
            checks["tvmazeFeaturesAreOptIn"] = tvmazeFlags.allSatisfy { !fresh[keyPath: $0.1] } && !fresh.onlineHistoryThumbnails
                && !fresh.tvmazeLookupsEnabled && !fresh.tvmazeNeedsEpisodes
            for (label, flag) in tvmazeFlags {
                let isolated = PlayerPreferences(defaults: UserDefaults(suiteName: name + ".flag")!)
                isolated[keyPath: flag] = true
                checks["tvmazePersists-\(label)"] = PlayerPreferences(defaults: UserDefaults(suiteName: name + ".flag")!)[keyPath: flag]
                UserDefaults(suiteName: name + ".flag")?.removePersistentDomain(forName: name + ".flag")
            }
            let lookups = PlayerPreferences(defaults: UserDefaults(suiteName: name + ".lookups")!)
            lookups.tvmazeAlternateTitles = true; lookups.tvmazeHighResolutionPosters = true; lookups.tvmazeCast = true
            checks["tvmazeModifiersAloneSendNothing"] = !lookups.tvmazeLookupsEnabled
            lookups.tvmazeMissingEpisodes = true
            checks["tvmazeEpisodeFeaturesNeedEpisodeList"] = lookups.tvmazeLookupsEnabled && lookups.tvmazeNeedsEpisodes
            lookups.resetPlayback()
            checks["playbackResetPreservesTVmazeFeatures"] = lookups.tvmazeMissingEpisodes && lookups.tvmazeCast
            lookups.resetTVmaze()
            checks["tvmazeResetTurnsEverythingOff"] = tvmazeFlags.allSatisfy { !lookups[keyPath: $0.1] } && !lookups.onlineHistoryThumbnails
            UserDefaults(suiteName: name + ".lookups")?.removePersistentDomain(forName: name + ".lookups")
            checks["resetPlaybackRestoresEfficientRendering"] = PlayerPreferences(defaults: store).videoRenderingQuality == .efficient
            checks["resetPlaybackRestoresAsk"] = PlayerPreferences(defaults: store).nextFileBehavior == .ask
            store.set(["autoplayNext": true], forKey: "playbackPreferences")
            checks["legacyPlaybackUsesEfficientRendering"] = PlayerPreferences(defaults: store).videoRenderingQuality == .efficient
            checks["legacyAutoplayRequiresConsent"] = PlayerPreferences(defaults: store).nextFileBehavior == .ask
            store.set(["nextFileBehavior": "invalid"], forKey: "playbackPreferences")
            checks["invalidNextFileSettingAsks"] = PlayerPreferences(defaults: store).nextFileBehavior == .ask
            store.set(["videoRenderingQuality": "invalid"], forKey: "playbackPreferences")
            checks["invalidRenderingQualityFallsBackToEfficient"] = PlayerPreferences(defaults: store).videoRenderingQuality == .efficient
            settings.finderTags = false; settings.finderComments = false
            let finderRestored = PlayerPreferences(defaults: store)
            checks["finderPreferencesPersist"] = !finderRestored.finderTags && !finderRestored.finderComments
            finderRestored.finderComments = true
            let finderIndependent = PlayerPreferences(defaults: store)
            checks["finderPreferencesAreIndependent"] = !finderIndependent.finderTags && finderIndependent.finderComments
            let folder = FileManager.default.temporaryDirectory.appendingPathComponent("player-finder-settings-\(UUID().uuidString)")
            do {
                try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
                defer { try? FileManager.default.removeItem(at: folder) }
                let first = folder.appendingPathComponent("First.mkv"), second = folder.appendingPathComponent("Second.mkv")
                try Data().write(to: first); try Data().write(to: second)
                try FinderTags.write(["last-seen", "Favorite"], to: first)
                let tracking = FinderTracking()
                _ = tracking.configure(tags: false, comments: true)
                tracking.markOpened(second)
                await withCheckedContinuation { continuation in tracking.flush { continuation.resume() } }
                checks["disabledTaggingLeavesFilesUntouched"] = try FinderTags.read(first) == ["last-seen", "Favorite"] && FinderTags.read(second).isEmpty
                _ = tracking.configure(tags: true, comments: false)
                tracking.markOpened(second)
                await withCheckedContinuation { continuation in tracking.flush { continuation.resume() } }
                checks["taggingWorksWithoutComments"] = try FinderTags.read(first) == ["Favorite"] && FinderTags.read(second) == ["last-seen\n4"]
                _ = tracking.configure(tags: false, comments: false)
                tracking.markOpened(first)
                await withCheckedContinuation { continuation in tracking.flush { continuation.resume() } }
                checks["disablingTagsPreservesExistingMark"] = try FinderTags.read(first) == ["Favorite"] && FinderTags.read(second) == ["last-seen\n4"]
            } catch { checks["finderSettingsFixture"] = false }
            settings.controllerHeight = 72; settings.skin = "Paper"; settings.appearance = "Light"
            settings.previousNext = false; settings.accentHex = "337799"
            settings.setBackground(Color(red: 0.9, green: 0.85, blue: 0.8))
            let restored = PlayerPreferences(defaults: store)
            checks["preferencesPersist"] = restored.controllerHeight == 72 && restored.skin == "Paper"
                && restored.appearance == "Light" && !restored.previousNext && restored.accentHex == "337799"
            checks["backgroundPersists"] = restored.backgroundOverrides == settings.backgroundOverrides
                && restored.backgroundOverrides["Light"] != nil && restored.colorScheme == .light
            restored.appearance = "Dark"
            checks["backgroundIsPerAppearance"] = restored.backgroundOverrides["Dark"] == nil
            restored.setBackground(.white)
            checks["customBackgroundKeepsReadableContrast"] = restored.colorScheme == .light && restored.resolvedMode == "Dark"
            restored.resetBackground()
            checks["skinBackgroundRestores"] = restored.backgroundOverrides["Dark"] == nil && restored.colorScheme == .dark
            restored.accentHex = "F5A664"
            checks["explicitOrangePersists"] = PlayerPreferences(defaults: store).accentHex == "F5A664"
            let blueIcon = AppIcon.image(accent: .systemBlue).tiffRepresentation
            let redIcon = AppIcon.image(accent: .systemRed).tiffRepresentation
            checks["iconReflectsAccent"] = blueIcon != nil && redIcon != nil && blueIcon != redIcon
            restored.reset()
            let reset = PlayerPreferences(defaults: store)
            checks["resetPersistsDefaults"] = reset.controllerHeight == 48 && reset.skin == "Mineral"
                && reset.appearance == "Dark" && reset.previousNext && reset.accentHex == AppIcon.defaultAccent && reset.backgroundOverrides.isEmpty
            let shortcut = testKey(code: 43, characters: ",", modifiers: .command)
            checks["commandCommaHandled"] = NSApp.mainMenu?.performKeyEquivalent(with: shortcut) == true
            try? await Task.sleep(nanoseconds: 400_000_000)
            checks["settingsWindowOpened"] = preferencesWindow?.contentView != nil
            checks["settingsStayHeadless"] = !CommandLine.arguments.contains("--headless") || preferencesWindow?.isVisible == false
            if let view = preferencesWindow?.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                view.cacheDisplay(in: view.bounds, to: bitmap)
                try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: "/tmp/player-preferences.png"))
            }
            for destination in SettingsPage.allCases {
                preferencesWindow?.contentView = NSHostingView(rootView: PreferencesView(page: destination, tabFocus: preferencesWindow?.tabFocus))
                try? await Task.sleep(nanoseconds: 150_000_000)
                if let view = preferencesWindow?.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                    view.cacheDisplay(in: view.bounds, to: bitmap)
                    let page = switch destination {
                    case .finder: "integrations"
                    case .tvmaze: "integrations-tvmaze"
                    default: destination.rawValue.lowercased()
                    }
                    try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: "/tmp/player-settings-\(page).png"))
                }
            }
            preferencesWindow?.performClose(nil)
            checks["closingSettingsKeepsPlayerOpen"] = preferencesWindow?.isVisible == false && NSApp.windows.contains(window)
            showPreferences()
            checks["settingsCanReopen"] = preferencesWindow?.contentView != nil
                && (CommandLine.arguments.contains("--headless") ? preferencesWindow?.isVisible == false : preferencesWindow?.isVisible == true)
            preferencesWindow?.close()
            checks.merge(await captureAppearanceTransitions(model: model)) { _, new in new }
            checks.merge(await captureControllerLayouts(model: model)) { _, new in new }
            window.appearance = PlayerPreferences.shared.nativeAppearance
            let data = try? JSONSerialization.data(withJSONObject: checks, options: [.prettyPrinted, .sortedKeys])
            try? data?.write(to: URL(fileURLWithPath: "/tmp/player-preferences-checks.json"))
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let result = try? JSONSerialization.data(withJSONObject: ["preferencesChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? result.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
    }

    private func runSleepSmokeTest() {
        model.volume = 0
        Task { @MainActor in
            func settle() async { try? await Task.sleep(nanoseconds: 300_000_000) }
            func hasSystemAssertion(_ id: IOPMAssertionID?) -> Bool {
                guard let id, let properties = IOPMAssertionCopyProperties(id)?.takeRetainedValue() as? [String: Any] else { return false }
                return properties[kIOPMAssertionTypeKey] as? String == kIOPMAssertionTypePreventUserIdleDisplaySleep
                    && properties[kIOPMAssertionLevelKey] as? Int == Int(kIOPMAssertionLevelOn)
            }
            for _ in 0..<20 { await settle(); if model.loaded { break } }
            guard let power = playbackPower, let video = model.media else { NSApp.terminate(nil); return }
            let initial = power.assertionID
            var checks = ["playingVideoHoldsSystemDisplayAssertion": hasSystemAssertion(initial)]
            await settle()
            checks["playbackKeepsOneAssertion"] = initial != nil && power.assertionID == initial
            model.togglePause(); await settle()
            checks["pauseReleasesSystemAssertion"] = power.assertionID == nil && !hasSystemAssertion(initial)
            model.togglePause(); await settle()
            checks["resumeReacquiresSystemAssertion"] = hasSystemAssertion(power.assertionID)
            model.seek(model.duration - 0.3)
            for _ in 0..<20 { await settle(); if model.paused { break } }
            await settle()
            checks["endOfVideoReleasesAssertion"] = model.mpv.flag("eof-reached") && power.assertionID == nil
            model.togglePause(); await settle()
            checks["replayKeepsDisplayAwake"] = hasSystemAssertion(power.assertionID)
            model.showHistory(); await settle()
            checks["historyReleasesAssertion"] = power.assertionID == nil
            model.open(video.deletingLastPathComponent().appendingPathComponent("Audio only.m4a"))
            for _ in 0..<20 { await settle(); if model.loaded { break } }
            checks["audioOnlyAllowsDisplaySleep"] = model.loaded && !model.paused && power.assertionID == nil
            model.open(video)
            for _ in 0..<20 { await settle(); if model.loaded { break } }
            let beforeStop = power.assertionID
            checks["videoAfterAudioReacquiresAssertion"] = hasSystemAssertion(beforeStop)
            power.stop(); await settle()
            checks["shutdownReleasesSystemAssertion"] = power.assertionID == nil && !hasSystemAssertion(beforeStop)
            checks["headlessKeepsWindowsHidden"] = !NSApp.windows.contains(where: { $0.isVisible })
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: ["sleepChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
    }

    private func runFullscreenControlsSmokeTest() {
        model.volume = 0
        Task { @MainActor in await self.fullscreenControlsSmokeTest() }
    }

    // A method rather than one long Task closure: Swift 6.2 times out type-checking the closure.
    @MainActor private func fullscreenControlsSmokeTest() async {
        func settle() async { try? await Task.sleep(nanoseconds: 300_000_000) }
        for _ in 0..<60 { await settle(); if model.loaded { break } }
        var energyChecks: [String: Bool] = [:]
        if let idleEngine = try? MPVEngine() {
            var trackNotifications = 0
            idleEngine.onTracksChanged = { trackNotifications += 1 }
            await settle()
            energyChecks["engineDeliversInitialEvents"] = trackNotifications > 0
            let drains = idleEngine.eventDrainCount
            try? await Task.sleep(nanoseconds: 1_000_000_000)
            energyChecks["idleEngineDoesNotPoll"] = idleEngine.eventDrainCount == drains
            // Queue a wakeup and destroy its owner before the run loop drains it.
            for _ in 0..<20 { _ = try? MPVEngine() }
            await settle()
            energyChecks["queuedWakeupTeardownSurvives"] = true
        }
        var time: TimeInterval = 0
        var active = true
        var hides = 0
        var shows = 0
        let controller = FullscreenControls(model: model, window: window,
            now: { time }, isActive: { active }, hideCursor: { hides += 1 }, showCursor: { shows += 1 })
        energyChecks["windowedControlsHaveNoTimer"] = !controller.hasPendingHide
        model.isFullscreen = true
        await settle()
        energyChecks["fullscreenSchedulesSingleHide"] = controller.hasPendingHide
        controller.update()
        let initialVideoSize = findVideo(in: window.contentView)?.bounds.size
        var checks = ["fullscreenStartsWithUnobstructedVideo": !model.fullscreenControlsVisible]
        checks.merge(energyChecks) { _, new in new }
        checks.merge(hudVisibilityChecks()) { _, new in new }
        if let movement = NSEvent.mouseEvent(with: .mouseMoved, location: NSPoint(x: 400, y: 300),
            modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime,
            windowNumber: window.windowNumber, context: nil, eventNumber: 0, clickCount: 0, pressure: 0) {
            NSApp.sendEvent(movement)
        }
        await settle()
        checks["movementRevealsControls"] = model.fullscreenControlsVisible && !controller.cursorHidden
        let savedSubtitlePosition = PlayerPreferences.shared.subtitlePosition
        let raisedSubtitlePosition = model.mpv.number("sub-pos") ?? 100
        checks["fullscreenHUDRaisesSubtitles"] = raisedSubtitlePosition < savedSubtitlePosition
            && model.fullscreenHUDHeight > 0 && model.fullscreenVideoHeight > model.fullscreenHUDHeight
        checks["fullscreenSubtitlesClearMeasuredHUD"] = (1 - raisedSubtitlePosition / 100) * model.fullscreenVideoHeight
            >= model.fullscreenHUDHeight + 7.9
        checks["fullscreenHUDPreservesSubtitlePreference"] = PlayerPreferences.shared.subtitlePosition == savedSubtitlePosition
        checks["controlsOverlayWithoutResizingVideo"] = initialVideoSize != nil && findVideo(in: window.contentView)?.bounds.size == initialVideoSize
        let preferences = PlayerPreferences.shared
        let savedControllerHeight = preferences.controllerHeight
        preferences.controllerHeight = 120
        await settle()
        checks["fullscreenSubtitlesFollowTallerHUD"] = model.fullscreenHUDHeight >= 120
            && (model.mpv.number("sub-pos") ?? 100) < raisedSubtitlePosition
        preferences.subtitlePosition = 30
        await settle()
        checks["fullscreenHUDPreservesAlreadyRaisedSubtitles"] = model.mpv.number("sub-pos") == 30
        preferences.subtitlePosition = savedSubtitlePosition
        preferences.controllerHeight = savedControllerHeight
        await settle()
        time = 2.9; controller.update()
        checks["visibleBeforeIdleDeadline"] = model.fullscreenControlsVisible && hides == 0
        time = 3.1; controller.update(); controller.update()
        checks["idleHidesControlsAndCursorOnce"] = !model.fullscreenControlsVisible && controller.cursorHidden && hides == 1
        if !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion {
            checks["fullscreenHUDStaysPresentForFadeOut"] = model.fullscreenHUD.progress == 1
            try? await Task.sleep(nanoseconds: 80_000_000)
            let intermediate = model.fullscreenHUD.progress
            checks["fullscreenHUDAndSubtitlesTweenTogether"] = intermediate > 0 && intermediate < 1
                && (model.mpv.number("sub-pos") ?? 100) > raisedSubtitlePosition
                && (model.mpv.number("sub-pos") ?? 100) < savedSubtitlePosition
        }
        await settle()
        checks["fullscreenIdleRestoresSubtitlePosition"] = model.mpv.number("sub-pos") == savedSubtitlePosition
        controller.pointerActivity()
        checks["movementRestoresCursor"] = model.fullscreenControlsVisible && !controller.cursorHidden && shows == 1
        model.fullscreenControlsHovered = true
        time = 10; controller.update()
        checks["hoverKeepsControlsVisible"] = model.fullscreenControlsVisible && !controller.cursorHidden
        model.fullscreenControlsHovered = false
        model.isSeeking = true
        time = 20; controller.update()
        checks["heldScrubKeepsControlsVisible"] = model.fullscreenControlsVisible && !controller.cursorHidden
        model.isSeeking = false
        model.fullscreenPopoverOpen = true
        time = 30; controller.update()
        checks["popoverKeepsControlsVisible"] = model.fullscreenControlsVisible && !controller.cursorHidden
        model.fullscreenPopoverOpen = false
        NotificationCenter.default.post(name: NSMenu.didBeginTrackingNotification, object: NSMenu())
        time = 35; controller.update()
        checks["openMenuKeepsControlsVisible"] = model.fullscreenControlsVisible && !controller.cursorHidden
        NotificationCenter.default.post(name: NSMenu.didEndTrackingNotification, object: NSMenu())
        model.showShortcuts = true
        time = 40; controller.update()
        checks["sheetKeepsCursorVisible"] = !controller.cursorHidden
        model.showShortcuts = false
        time = 44; controller.update()
        active = false; controller.update()
        checks["leavingWindowRestoresCursor"] = !controller.cursorHidden && !model.fullscreenControlsVisible && shows == hides
        active = true; controller.update()
        time = 48; controller.update()
        model.isFullscreen = false; controller.update()
        checks["leavingFullscreenCancelsHide"] = !controller.hasPendingHide
        checks["exitingFullscreenRestoresCursor"] = !controller.cursorHidden && !model.fullscreenControlsVisible && shows == hides
        checks["exitingFullscreenRestoresSubtitlePosition"] = model.mpv.number("sub-pos") == savedSubtitlePosition
        controller.pointerActivity()
        checks["windowedMovementDoesNotRevealOverlay"] = !model.fullscreenControlsVisible
        model.isFullscreen = true; controller.update()
        await settle()
        time = 52; controller.update()
        toggleSubtitles()
        if !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion {
            try? await Task.sleep(nanoseconds: 80_000_000)
            window.contentView?.layoutSubtreeIfNeeded()
            let width = findVideo(in: window.contentView)?.superview?.bounds.width ?? 0
            checks["fullscreenSubtitlePanelAnimatesVideoWidth"] = width < (initialVideoSize?.width ?? 0)
                && width > (initialVideoSize?.width ?? 0) - 321
                && model.subtitlePanelVisibility.progress > 0 && model.subtitlePanelVisibility.progress < 1
        }
        await settle()
        controller.update()
        let panelVideoSize = findVideo(in: window.contentView)?.bounds.size
        checks["subtitleShortcutOpensPanelInFullscreen"] = model.showSubtitles
            && initialVideoSize != nil && panelVideoSize != nil
            && abs(initialVideoSize!.width - panelVideoSize!.width - 321) < 1
        checks["openingSubtitlePanelRestoresCursor"] = !controller.cursorHidden && model.fullscreenControlsVisible
        time = 60; controller.update()
        checks["subtitlePanelKeepsControlsAndCursorVisible"] = !controller.cursorHidden && model.fullscreenControlsVisible
        await captureLayouts("fullscreen-subtitle-timing")
        toggleSubtitles()
        await settle()
        checks["closingSubtitlePanelRestoresVideoWidth"] = !model.showSubtitles
            && findVideo(in: window.contentView)?.bounds.size == initialVideoSize
        time = 64; controller.update()
        checks["closingSubtitlePanelRestoresIdleHiding"] = controller.cursorHidden && !model.fullscreenControlsVisible
        controller.stop()
        checks["shutdownBalancesCursorHiding"] = shows == hides && !controller.cursorHidden
        model.isFullscreen = false
        await settle()
        let windowedVideoSize = findVideo(in: window.contentView)?.bounds.size
        toggleSubtitles()
        if !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion {
            try? await Task.sleep(nanoseconds: 80_000_000)
            window.contentView?.layoutSubtreeIfNeeded()
            let progress = model.subtitlePanelVisibility.progress
            let width = findVideo(in: window.contentView)?.superview?.bounds.width ?? 0
            checks["windowedSubtitlePanelAnimatesVideoWidth"] = progress > 0 && progress < 1
                && width < (windowedVideoSize?.width ?? 0) && width > (windowedVideoSize?.width ?? 0) - 321
            print("Windowed pane transition: progress=\(progress), width=\(width), closedWidth=\(windowedVideoSize?.width ?? 0)")
            toggleSubtitles()
            checks["subtitlePanelReversesWithoutJump"] = model.subtitlePanelVisibility.progress == progress
            toggleSubtitles()
        }
        await settle()
        checks["windowedSubtitlePanelFinishesOpening"] = model.subtitlePanelVisibility.progress == 1
            && abs((windowedVideoSize?.width ?? 0) - (findVideo(in: window.contentView)?.bounds.width ?? 0) - 321) < 1
        toggleSubtitles()
        if !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion {
            try? await Task.sleep(nanoseconds: 80_000_000)
            checks["subtitlePanelRemainsPresentWhileClosing"] = !model.showSubtitles
                && model.subtitlePanelVisibility.progress > 0 && model.subtitlePanelVisibility.progress < 1
        }
        await settle()
        checks["windowedSubtitlePanelRestoresVideoSize"] = model.subtitlePanelVisibility.progress == 0
            && findVideo(in: window.contentView)?.bounds.size == windowedVideoSize
        checks["headlessKeepsWindowsHidden"] = !NSApp.windows.contains(where: { $0.isVisible })
        if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
           let data = try? JSONSerialization.data(withJSONObject: ["fullscreenControlsChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
            try? data.write(to: URL(fileURLWithPath: path))
        }
        NSApp.terminate(nil)
    }

    private func runMediaKeysSmokeTest() {
        model.volume = 0
        Task { @MainActor in
            func settle() async { try? await Task.sleep(nanoseconds: 300_000_000) }
            for _ in 0..<30 { await settle(); if model.loaded { break } }
            guard let remote = mediaRemote else { NSApp.terminate(nil); return }
            var checks = ["loadedFileHasNowPlayingInfo": remote.info != nil && remote.state == .playing]
            checks["nativeWindowMenuRegistered"] = NSApp.windowsMenu != nil
                && NSApp.mainMenu?.items.contains(where: { $0.submenu === NSApp.windowsMenu }) == true
            checks["nativeWindowMenuHasStandardActions"] = NSApp.windowsMenu?.items.contains(where: {
                $0.action == #selector(NSWindow.performZoom(_:))
            }) == true && NSApp.windowsMenu?.items.contains(where: {
                $0.action == #selector(NSWindow.performMiniaturize(_:))
            }) == true
            checks["nativeTitlebarShowsCurrentFile"] = window.title == model.media?.deletingPathExtension().lastPathComponent
                && window.subtitle == model.media?.deletingLastPathComponent().lastPathComponent && window.toolbar?.isVisible == true
            if let video = findVideo(in: window.contentView), let content = window.contentView {
                let frame = video.convert(video.bounds, to: content)
                let topInset = content.isFlipped ? frame.minY - content.bounds.minY : content.bounds.maxY - frame.maxY
                checks["videoUsesFormerHeaderSpace"] = abs(topInset) < 2
            } else { checks["videoUsesFormerHeaderSpace"] = false }
            if let playerWindow = window as? PlayerWindow {
                func mouse(_ point: NSPoint, clicks: Int = 2) -> NSEvent {
                    NSEvent.mouseEvent(with: .leftMouseDown, location: point, modifierFlags: [],
                        timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
                        context: nil, eventNumber: 0, clickCount: clicks, pressure: 1)!
                }
                func titlePoint() -> NSPoint {
                    NSPoint(x: window.frame.width / 2, y: (window.contentLayoutRect.maxY + window.frame.height) / 2)
                }
                let originalFrame = window.frame
                let desktop = window.screen?.visibleFrame
                checks["singleTitlebarClickDoesNotZoom"] = !playerWindow.handleTitlebarDoubleClick(mouse(titlePoint(), clicks: 1))
                checks["titlebarDoubleClickHandled"] = playerWindow.handleTitlebarDoubleClick(mouse(titlePoint()))
                await settle()
                checks["titlebarFillsDesktopWithoutFullscreen"] = window.frame == desktop && !window.styleMask.contains(.fullScreen) && !model.isFullscreen
                _ = playerWindow.handleTitlebarDoubleClick(mouse(titlePoint()))
                await settle()
                checks["titlebarDoubleClickRestoresSize"] = window.frame == originalFrame
                checks["videoDoubleClickIsNotConsumedByTitlebar"] = !playerWindow.handleTitlebarDoubleClick(mouse(NSPoint(x: 300, y: 200)))
                if let button = window.standardWindowButton(.closeButton) {
                    let point = button.convert(NSPoint(x: button.bounds.midX, y: button.bounds.midY), to: nil)
                    checks["titlebarDoesNotInterceptTrafficLights"] = !playerWindow.handleTitlebarDoubleClick(mouse(point))
                }
            } else { checks["titlebarDoubleClickHandled"] = false }
            checks["mediaKeyPauses"] = remote.handle(.toggle) == .success && model.paused
            checks["pauseCommandIsIdempotent"] = remote.handle(.pause) == .success && model.paused
            checks["mediaKeyResumes"] = remote.handle(.toggle) == .success && !model.paused
            checks["playCommandIsIdempotent"] = remote.handle(.play) == .success && !model.paused
            NSApp.sendEvent(testKey(code: 100, characters: String(UnicodeScalar(NSF8FunctionKey)!)))
            checks["standardF8Pauses"] = model.paused
            NSApp.sendEvent(testKey(code: 100, characters: String(UnicodeScalar(NSF8FunctionKey)!), isRepeat: true))
            checks["holdingF8DoesNotToggleRepeatedly"] = model.paused
            _ = remote.handle(.pause)
            await settle()
            checks["pausedStatePublished"] = remote.state == .paused
            model.seek(8)
            await settle()
            checks["seekUpdatesNowPlayingTime"] = abs((remote.info?[MPNowPlayingInfoPropertyElapsedPlaybackTime] as? Double ?? -1) - model.position) < 0.3
            model.togglePause()
            await settle()
            checks["ordinaryPlaybackUpdatesState"] = remote.state == .playing
            let original = model.media
            checks["remoteNextOpensFollowingFile"] = remote.handle(.next) == .success && model.media?.lastPathComponent == "Z next.mkv"
            for _ in 0..<20 { await settle(); if model.loaded { break } }
            checks["lastFileDisablesNext"] = !remote.canHandle(.next) && remote.canHandle(.previous)
            checks["nativeTitlebarFollowsNavigation"] = window.title == "Z next"
                && (window.toolbar?.items.first(where: { $0.itemIdentifier.rawValue == "PlayerFolderPosition" })?.view as? NSTextField)?.stringValue == "3 / 3"
            checks["nextDoesNotWrapAtFolderEnd"] = remote.handle(.next) == .noSuchContent && model.media?.lastPathComponent == "Z next.mkv"
            checks["remotePreviousOpensPreviousFile"] = remote.handle(.previous) == .success && model.media == original
            for _ in 0..<20 { await settle(); if model.loaded { break } }
            NSApp.sendEvent(testKey(code: 98, characters: String(UnicodeScalar(NSF7FunctionKey)!)))
            checks["standardF7OpensPreviousFile"] = model.media?.lastPathComponent == "A previous.mkv"
            for _ in 0..<20 { await settle(); if model.loaded { break } }
            checks["firstFileDisablesPrevious"] = !remote.canHandle(.previous) && remote.canHandle(.next)
            checks["previousDoesNotWrapAtFolderStart"] = remote.handle(.previous) == .noSuchContent && model.media?.lastPathComponent == "A previous.mkv"
            NSApp.sendEvent(testKey(code: 101, characters: String(UnicodeScalar(NSF9FunctionKey)!)))
            checks["standardF9OpensNextFile"] = model.media == original
            for _ in 0..<20 { await settle(); if model.loaded { break } }
            NSApp.sendEvent(testKey(code: 101, characters: String(UnicodeScalar(NSF9FunctionKey)!), isRepeat: true))
            NSApp.sendEvent(testKey(code: 98, characters: String(UnicodeScalar(NSF7FunctionKey)!), isRepeat: true))
            checks["holdingNavigationKeysDoesNotSkipFiles"] = model.media == original
            model.isFullscreen = true
            await settle()
            checks["fullscreenStateHidesTitlebar"] = window.toolbar?.isVisible == false && window.titleVisibility == .hidden
            model.isFullscreen = false
            await settle()
            checks["windowedStateRestoresTitlebar"] = window.toolbar?.isVisible == true && window.titleVisibility == .visible
            checks["historyShortcutWorks"] = NSApp.mainMenu?.performKeyEquivalent(with:
                testKey(code: 4, characters: "H", modifiers: [.command, .shift])) == true && model.media == nil
            await settle()
            checks["homeClearsNativePlaybackTitle"] = window.title == "Player" && window.subtitle.isEmpty && window.toolbar?.isVisible == false
            checks["historyReleasesNowPlaying"] = remote.info == nil && remote.state == .stopped
            checks["emptyPlayerIgnoresMediaKey"] = remote.handle(.toggle) == .noActionableNowPlayingItem
            checks["emptyPlayerIgnoresNavigation"] = remote.handle(.previous) == .noActionableNowPlayingItem && remote.handle(.next) == .noActionableNowPlayingItem
            checks["headlessKeepsWindowsHidden"] = !NSApp.windows.contains(where: { $0.isVisible })
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: ["mediaKeyChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
    }

    private func runCompletionSmokeTest() {
        model.volume = 0
        Task { @MainActor in
            func settle(_ seconds: Double) async { try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000)) }
            @MainActor func findSlider(_ view: NSView?) -> TimelineSlider? {
                if let slider = view as? TimelineSlider { return slider }
                for child in view?.subviews ?? [] { if let slider = findSlider(child) { return slider } }
                return nil
            }
            for _ in 0..<70 { await settle(0.1); if model.mpv.flag("eof-reached") { break } }
            var checks = ["shortClipReachesEOF": model.mpv.flag("eof-reached") && abs(model.duration - 4) < 0.01]
            let decoderPosition = model.mpv.number("time-pos") ?? -1
            var pinned = true, sliderPinned = true
            for _ in 0..<6 {
                await settle(0.25)
                pinned = pinned && abs(model.position - model.duration) < 0.001 && model.paused
                if let slider = findSlider(window.contentView) { sliderPinned = sliderPinned && abs(slider.doubleValue - slider.maxValue) < 0.001 }
                else { sliderPinned = false }
            }
            checks["finishedTimelineStaysAtDuration"] = pinned
            checks["finishedSliderStaysFull"] = sliderPinned
            checks["finishedTimeMatchesDurationLabel"] = clockTime(model.position) == clockTime(model.duration)
            model.save()
            if let media = model.media { checks["completedPositionSavesAtDuration"] = abs(RecordStore().load(for: media).position - model.duration) < 0.001 }
            model.seek(1); await settle(0.5)
            checks["canSeekBackAfterCompletion"] = abs(model.position - 1) < 0.1 && model.paused && !model.mpv.flag("eof-reached")
            model.seek(2.5); await settle(0.5)
            checks["pausingNearEndDoesNotFinishEarly"] = abs(model.position - 2.5) < 0.1 && model.paused
            // A paused seek to the final frame is not EOF. Play through the
            // remaining frames before checking the replay action.
            model.seek(model.duration - 0.5)
            if model.paused { model.togglePause() }
            for _ in 0..<30 { await settle(0.1); if model.mpv.flag("eof-reached") { break } }
            let replayingFromEOF = model.mpv.flag("eof-reached")
            model.togglePause(); await settle(0.6)
            checks["playRestartsCompletedVideo"] = replayingFromEOF && !model.paused && model.position > 0.1 && model.position < 2
            let result: [String: Any] = ["completionChecks": checks, "decoderEndPosition": decoderPosition, "duration": model.duration]
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
    }

    private func runPictureInPictureSmokeTest() {
        model.volume = 0; model.mpv.validateFrames = true
        Task { @MainActor in
            func settle(_ seconds: Double = 0.5) async { try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000)) }
            await settle(3)
            if !model.paused { model.togglePause() }
            model.seek(8)
            if let track = model.subtitleTracks.first { model.chooseSubtitle(track.id) }
            model.nudge(0.25)
            await settle()
            let original = findVideo(in: window.contentView)
            let media = model.media, subtitle = model.selectedSubtitleID, delay = model.sync.offset
            var checks: [String: Bool] = [:]
            model.mpv.renderedVideo = false
            checks["shortcutOpensPiP"] = NSApp.mainMenu?.performKeyEquivalent(with: testKey(code: 35, characters: "p", modifiers: [.command, .option])) == true
            await settle()
            let panel = pictureInPicture?.window
            checks["sameRendererMovesIntoPiP"] = model.isPictureInPicture && panel != nil && original?.window === panel && pictureInPicture?.video === original
            checks["enteringPiPHidesMainWindow"] = !window.isVisible
            checks["videoRendersInPiP"] = model.mpv.rendererReady && model.mpv.renderedVideo
            checks["pauseAndTimingPreserved"] = model.paused && abs(model.position - 8) < 0.2 && model.selectedSubtitleID == subtitle && model.sync.offset == delay
            checks["floatsAcrossSpaces"] = panel?.level == .floating && panel?.hidesOnDeactivate == false
                && panel?.collectionBehavior.contains(.canJoinAllSpaces) == true && panel?.collectionBehavior.contains(.fullScreenAuxiliary) == true
            checks["resizesWithVideoAspect"] = panel?.styleMask.contains(.resizable) == true && abs((panel?.contentAspectRatio.width ?? 0) - 16.0 / 9.0) < 0.02
            if let panel { checks.merge(pictureInPictureResizeChecks(panel)) { _, new in new } }
            checks.merge(pictureInPicturePlacementChecks()) { _, new in new }
            if let panel { checks.merge(await pictureInPictureControlsChecks(panel: panel, model: model)) { _, new in new } }
            if let panel, CommandLine.arguments.contains("--pip-pointer-test"), !CommandLine.arguments.contains("--headless") {
                checks.merge(await pictureInPicturePointerChecks(panel)) { _, new in new }
            }
            if let directory = ProcessInfo.processInfo.environment["PLAYER_UI_SCREENSHOT_DIR"], let view = panel?.contentView,
               let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                try? FileManager.default.createDirectory(atPath: directory, withIntermediateDirectories: true)
                view.cacheDisplay(in: view.bounds, to: bitmap)
                try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: directory).appendingPathComponent("pip.png"))
            }
            if let panel {
                let space = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime,
                                            windowNumber: panel.windowNumber, context: nil, characters: " ", charactersIgnoringModifiers: " ", isARepeat: false, keyCode: 49)!
                NSApp.postEvent(space, atStart: false); await settle(0.8)
                checks["spacePlaysInPiP"] = !model.paused && model.position > 8.2
                model.togglePause()
                let position = model.position
                if let screen = panel.screen?.visibleFrame {
                    panel.setFrameOrigin(NSPoint(x: screen.maxX - panel.frame.width - 8, y: screen.maxY - panel.frame.height - 10))
                    pictureInPicture?.finishMoving()
                    checks["piPDragCompletionSnapsToCorner"] = abs(panel.frame.maxX - screen.maxX + 20) < 1
                        && abs(panel.frame.maxY - screen.maxY + 20) < 1
                }
                model.mpv.renderedVideo = false
                panel.performClose(nil); await settle()
                checks["closingPiPReleasesBackgroundCursor"] = !PictureInPictureBackgroundCursor.isEnabled
                checks["closingPiPRestoresSubtitlePosition"] = model.mpv.number("sub-pos") == PlayerPreferences.shared.subtitlePosition
                checks["closeReturnsVideoWithoutStopping"] = !model.isPictureInPicture && original?.window === window && model.media == media && abs(model.position - position) < 0.2
                if !CommandLine.arguments.contains("--headless") { checks["closingPiPRestoresMainWindow"] = window.isVisible }
                checks["videoRendersAfterReturn"] = model.mpv.renderedVideo && model.mpv.rendererReady
            }
            var repeats = true
            for _ in 0..<3 {
                togglePictureInPicture(); await settle(0.15)
                repeats = repeats && model.isPictureInPicture && pictureInPicture?.video === original
                if let expected = panel?.frame, let actual = pictureInPicture?.window?.frame {
                    checks["piPReopensAtSavedSizeAndPosition"] = abs(expected.minX - actual.minX) < 1
                        && abs(expected.minY - actual.minY) < 1 && abs(expected.width - actual.width) < 1 && abs(expected.height - actual.height) < 1
                }
                togglePictureInPicture(); await settle(0.15)
                repeats = repeats && !model.isPictureInPicture && findVideo(in: window.contentView) === original
            }
            checks["repeatedTogglesKeepOneRenderer"] = repeats
            if !CommandLine.arguments.contains("--headless") {
                fullscreen()
                for _ in 0..<40 {
                    await settle(0.1)
                    if window.styleMask.contains(.fullScreen) && !fullscreenTransition { break }
                }
                checks["enteredFullscreenForPiP"] = window.styleMask.contains(.fullScreen) && !fullscreenTransition
                togglePictureInPicture()
                for _ in 0..<40 { await settle(0.1); if model.isPictureInPicture { break } }
                checks["piPLeavesFullscreenCleanly"] = model.isPictureInPicture && !model.isFullscreen && original?.window === pictureInPicture?.window
                checks["fullscreenPiPHidesMainWindow"] = !window.isVisible && pictureInPicture?.window?.isVisible == true
                pictureInPicture?.stop(); await settle()
            }
            togglePictureInPicture(); await settle()
            if let media {
                model.open(media.deletingLastPathComponent().appendingPathComponent("Audio only.m4a"))
                await settle(1.2)
                checks["audioOnlyReturnsToMainWindow"] = !model.canPictureInPicture && !model.isPictureInPicture && pictureInPicture?.window == nil && original?.window === window
                if !CommandLine.arguments.contains("--headless") { checks["audioOnlyRestoresMainWindow"] = window.isVisible }
                model.open(media); await settle(1.2)
            }
            togglePictureInPicture(); await settle()
            model.showHistory(); await settle()
            checks["historyClosesPiP"] = !model.isPictureInPicture && pictureInPicture?.window == nil
            if CommandLine.arguments.contains("--headless") { checks["headlessKeepsWindowsHidden"] = !NSApp.windows.contains(where: { $0.isVisible }) }
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: ["pipChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
    }

    private func runPreviewSmokeTest() {
        model.volume = 0
        // Intros come from audio fingerprints only, and this fixture has no audio.
        // Mark the fixture's "Opening credits" chapter as the intro so refined
        // previews must keep both the segment label and the chapter name.
        model.smokeTestSegments = [.intro: IntroInterval(start: 7.5, end: 14)]
        Task { @MainActor in
            func settle(_ seconds: Double = 0.4) async { try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000)) }
            @MainActor func findSlider(_ view: NSView?) -> TimelineSlider? {
                if let slider = view as? TimelineSlider { return slider }
                for child in view?.subviews ?? [] { if let slider = findSlider(child) { return slider } }
                return nil
            }
            @MainActor func capture(_ view: NSView?, name: String) {
                guard let directory = ProcessInfo.processInfo.environment["PLAYER_UI_SCREENSHOT_DIR"],
                      let view, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) else { return }
                try? FileManager.default.createDirectory(atPath: directory, withIntermediateDirectories: true)
                view.cacheDisplay(in: view.bounds, to: bitmap)
                try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: directory).appendingPathComponent(name + ".png"))
            }
            await settle(3)
            if !model.paused { model.togglePause() }
            let initialPosition = model.position
            var checks: [String: Bool] = [:]
            var timings: [String: Double] = [:]
            if let media = model.media {
                let progressive = await progressivePreviewChecks(media: media)
                checks.merge(progressive.checks) { _, new in new }
                timings = progressive.timings
            }
            if let slider = findSlider(window.contentView) {
                @MainActor func hover(_ fraction: Double) {
                    let bar = (slider.cell as! PlayerSliderCell).paintedTrackRect(flipped: slider.isFlipped)
                    let point = slider.convert(NSPoint(x: bar.minX + bar.width * fraction, y: slider.bounds.midY), to: nil)
                    let event = NSEvent.mouseEvent(with: .mouseMoved, location: point, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime,
                                                  windowNumber: window.windowNumber, context: nil, eventNumber: 0, clickCount: 0, pressure: 0)!
                    // The pointer rests where the event put it, wherever the real one is.
                    slider.pointerLocation = { _ in point }
                    slider.mouseMoved(with: event)
                }
                hover(0.1)
                await settle(1)
                let panel = window.childWindows?.compactMap { $0 as? TimelinePreviewPanel }.first
                checks["hoverLoadsFrame"] = panel?.imageView.image != nil
                checks["retinaThumbnail"] = (panel?.imageView.image?.representations.first?.pixelsWide ?? 0) >= 400
                slider.hidePreview()
                var sawBlueDraft = false, sawYellowDraft = false
                for index in 1...40 {
                    hover(0.2 + 0.6 * Double(index) / 40)
                    await settle(0.015)
                    if panel?.timestamp.stringValue.contains("≈") == true, let color = previewSampleColor(panel) {
                        sawBlueDraft = sawBlueDraft || color.blueComponent > 0.8
                        sawYellowDraft = sawYellowDraft || (color.redComponent > 0.8 && color.greenComponent > 0.8)
                    }
                }
                checks["draftsAdvanceDuringContinuousHover"] = sawBlueDraft && sawYellowDraft
                await settle(1)
                checks["rapidHoverEndsAtLatestTime"] = panel?.timestamp.stringValue == clockTime(slider.maxValue * 0.8) && panel?.imageView.alphaValue == 1 && panel?.imageView.image != nil
                checks["previewDoesNotSeek"] = model.paused && abs(model.position - initialPosition) < 0.1
                capture(panel?.contentView, name: "timeline-preview")
                hover(7.49 / slider.maxValue); await settle(0.4)
                checks["beforeCutShowsCurrentFrame"] = (previewSampleColor(panel)?.redComponent ?? 0) > 0.8
                hover(7.51 / slider.maxValue); await settle(0.4)
                checks["afterCutShowsSelectedVideoFrame"] = model.timelineVideoStream == 1 && (previewSampleColor(panel)?.blueComponent ?? 0) > 0.8
                checks["refinementKeepsIntroAndChapter"] = panel?.timestamp.stringValue == "Intro · 0:07" && panel?.chapter.stringValue == "Opening credits"
                hover(0); await settle(0.7)
                checks["previewClampedAtLeftEdge"] = (panel?.frame.minX ?? 0) >= window.frame.minX
                hover(1); await settle(0.7)
                checks["previewClampedAtRightEdge"] = (panel?.frame.maxX ?? .infinity) <= window.frame.maxX
                checks["endpointKeepsPointerTime"] = panel?.timestamp.stringValue == clockTime(model.duration)
                checks["endpointShowsFinalChapterAndFrame"] = panel?.chapter.stringValue == "Act two" && (previewSampleColor(panel)?.blueComponent ?? 0) > 0.8
                // A widescreen frame gets a shorter card without cropping or empty bands.
                panel?.setCaption("0:00", chapter: nil)
                panel?.display(image: NSImage(size: NSSize(width: 480, height: 200)))
                checks["widescreenCardFitsFrame"] = abs((panel?.frame.height ?? 0) - (200 / 2.4 + 36)) < 1
                // A message below the controls moves the timeline under a resting pointer.
                @MainActor func timelineTop() -> CGFloat { window.convertToScreen(slider.convert(slider.bounds, to: nil)).maxY }
                hover(0.5); await settle(0.4)
                let restingTop = timelineTop()
                model.notice = "Timeline preview smoke test"; await settle(0.8)
                checks["previewLeavesWhenTimelineMovesAway"] = abs(timelineTop() - restingTop) > 16 && panel?.parent == nil && panel?.isVisible == false
                hover(0.5); await settle(0.4)
                slider.pointerLocation = { _ in slider.convert(NSPoint(x: slider.bounds.midX, y: slider.bounds.midY), to: nil) }
                let raisedTop = timelineTop()
                model.notice = nil; await settle(0.8)
                checks["previewFollowsMovedTimeline"] = abs(timelineTop() - raisedTop) > 16 && panel?.parent === window
                    && abs((panel?.frame.minY ?? 0) - timelineTop() - 10) < 1
                // Moves forwarded to a focused timeline from elsewhere in the window do not preview.
                let outside = slider.convert(NSPoint(x: slider.bounds.midX, y: slider.bounds.midY), to: nil)
                if let event = NSEvent.mouseEvent(with: .mouseMoved, location: NSPoint(x: outside.x, y: outside.y + 200), modifierFlags: [],
                                                  timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
                                                  context: nil, eventNumber: 0, clickCount: 0, pressure: 0) {
                    slider.mouseMoved(with: event)
                }
                checks["movesOutsideTimelineHidePreview"] = panel?.parent == nil
                hover(0.5); slider.hidePreview(); await settle(0.7)
                checks["lateFrameCannotReopenPreview"] = panel?.isVisible == false && panel?.parent == nil && panel?.imageView.image == nil
                PlayerPreferences.shared.timelinePreviews = false; await settle(0.15)
                hover(0.8); await settle(0.3)
                checks["disabledThumbnailsKeepTimeAndChapter"] = slider.thumbnailSource == nil && panel?.parent === window && panel?.imageView.image == nil
                    && panel?.timestamp.stringValue == clockTime(model.duration * 0.8) && panel?.chapter.stringValue == "Act two"
                PlayerPreferences.shared.timelinePreviews = true
                if let directory = model.media?.deletingLastPathComponent() {
                    model.open(directory.appendingPathComponent("Preview audio.m4a")); await settle(0.7)
                    hover(0.6); await settle(0.3)
                    checks["audioOnlyShowsTime"] = model.loaded && model.timelineVideoStream == nil && slider.thumbnailSource == nil && panel?.parent === window
                        && panel?.imageView.image == nil && panel?.timestamp.stringValue == clockTime(model.duration * 0.6)
                    model.open(directory.appendingPathComponent("Preview short.mp4")); await settle(0.7)
                    hover(0.8); await settle(0.4)
                    checks["subsecondClipUsesActualDuration"] = model.loaded && slider.maxValue > 0 && slider.maxValue < 1
                        && slider.maxValue == model.duration && (previewSampleColor(panel)?.blueComponent ?? 0) > 0.8
                        && panel?.timestamp.stringValue == "0:00"
                }
                slider.hidePreview()
            } else { checks["timelineFound"] = false }
            checks["commandSlashHandled"] = NSApp.mainMenu?.performKeyEquivalent(with: testKey(code: 44, characters: "/", modifiers: .command)) == true
            await settle(0.6)
            checks["shortcutSheetRequested"] = model.showShortcuts
            // SwiftUI presents native sheets only when their parent is onscreen.
            if CommandLine.arguments.contains("--headless") {
                checks["headlessKeepsWindowsHidden"] = !NSApp.windows.contains(where: { $0.isVisible })
            } else {
                checks["shortcutSheetPresented"] = window.attachedSheet != nil
            }
            capture(window.attachedSheet?.contentView, name: "shortcuts")
            _ = NSApp.mainMenu?.performKeyEquivalent(with: testKey(code: 44, characters: "/", modifiers: .command))
            await settle(0.5)
            checks["commandSlashClosesSheet"] = !model.showShortcuts && window.attachedSheet == nil
            let output = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"] ?? "/tmp/player-preview-checks.json"
            if let data = try? JSONSerialization.data(withJSONObject: ["previewChecks": checks, "previewTimings": timings], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: output))
            }
            NSApp.terminate(nil)
        }
    }

    private func runNextFileKeysSmokeTest() {
        model.volume = 0
        Task { @MainActor in
            @MainActor func waitForLoad(_ url: URL) async {
                for _ in 0..<40 {
                    if model.loaded && model.media == url && model.duration > 0 { return }
                    try? await Task.sleep(nanoseconds: 100_000_000)
                }
            }
            let original = model.media!
            let next = original.deletingLastPathComponent().appendingPathComponent("Episode 2.mkv")
            await waitForLoad(original)
            let preferences = PlayerPreferences.shared
            preferences.nextFileBehavior = .ask
            @MainActor func finish() async -> Bool {
                if !model.paused { model.togglePause() }
                model.seek(model.duration - 0.3, showFeedback: false)
                try? await Task.sleep(nanoseconds: 300_000_000)
                if model.paused { model.togglePause() }
                for _ in 0..<40 {
                    if model.paused && model.mpv.flag("eof-reached") { return true }
                    try? await Task.sleep(nanoseconds: 50_000_000)
                }
                return false
            }
            let reachedEOF = await finish()
            let prompt = model.nextFilePrompt ?? NextFilePrompt(current: original, next: next)
            // AppKit does not attach SwiftUI sheets to an ordered-out parent.
            // Exercise the same handler with a real offscreen prompt window.
            let sheet = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 448, height: 240),
                                 styleMask: [.titled], backing: .buffered, defer: false)
            sheet.contentView = NSHostingView(rootView: NextFilePromptView(model: model, prompt: prompt))
            sheet.contentView?.layoutSubtreeIfNeeded()
            @MainActor func key(_ code: UInt16, _ characters: String,
                                modifiers: NSEvent.ModifierFlags = [], repeatKey: Bool = false) -> NSEvent {
                NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: modifiers,
                                 timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: sheet.windowNumber,
                                 context: nil, characters: characters, charactersIgnoringModifiers: characters,
                                 isARepeat: repeatKey, keyCode: code)!
            }
            var checks: [String: Bool] = [:]
            // No UI tick should be needed to deliver callbacks while a sheet
            // owns the run loop. A deadline timer keeps this mode alive only.
            if let idleEngine = try? MPVEngine() {
                idleEngine.command(["set", "pause", "no"])
                try? await Task.sleep(nanoseconds: 100_000_000)
                let wakeup = RenderWakeup()
                var rendered = false, observedPause = false
                func stopWhenDelivered() {
                    if rendered && observedPause { CFRunLoopStop(CFRunLoopGetMain()) }
                }
                wakeup.onUpdate = { rendered = true; stopWhenDelivered() }
                idleEngine.onPlaybackStateChanged = {
                    observedPause = idleEngine.playbackState.paused
                    stopWhenDelivered()
                }
                let deadline = Timer(fire: Date().addingTimeInterval(0.5), interval: 0, repeats: false) { _ in }
                RunLoop.main.add(deadline, forMode: .modalPanel)
                let started = ProcessInfo.processInfo.systemUptime
                DispatchQueue.global().asyncAfter(deadline: .now() + 0.05) {
                    idleEngine.command(["set", "pause", "yes"])
                    wakeup.schedule()
                }
                func drainModalEvents() {
                    // AppKit can stop a nested run-loop invocation while
                    // processing window events; keep waiting for our callbacks.
                    while !(rendered && observedPause) {
                        let remaining = 0.5 - (ProcessInfo.processInfo.systemUptime - started)
                        guard remaining > 0 else { break }
                        CFRunLoopRunInMode(CFRunLoopMode(rawValue: RunLoop.Mode.modalPanel.rawValue as CFString), remaining, false)
                    }
                }
                drainModalEvents()
                checks["sheetReceivesPlaybackAndRenderEventsWithoutUITick"] = rendered && observedPause
                    && ProcessInfo.processInfo.systemUptime - started < 0.3
                if checks["sheetReceivesPlaybackAndRenderEventsWithoutUITick"] == false {
                    fputs("Sheet callbacks: render=\(rendered), pause=\(observedPause), elapsed=\(ProcessInfo.processInfo.systemUptime - started)\n", stderr)
                }
                idleEngine.onPlaybackStateChanged = nil
                deadline.invalidate()
            } else { checks["sheetReceivesPlaybackAndRenderEventsWithoutUITick"] = false }
            checks["promptComesFromRealEOF"] = reachedEOF && model.nextFilePrompt?.id == prompt.id
            checks["promptPreviousAtFolderStartDoesNotWrap"] = handleNextFilePromptKey(key(35, "p"), sheet: sheet)
                && model.media == original && model.nextFilePrompt?.id == prompt.id
                && model.indicator?.text == "First file in this folder"
            checks["promptIgnoresModifiedKeys"] = [NSEvent.ModifierFlags.shift, .command, .option, .control].allSatisfy {
                !handleNextFilePromptKey(key(45, "n", modifiers: $0), sheet: sheet)
                    && !handleNextFilePromptKey(key(35, "p", modifiers: $0), sheet: sheet)
            }
            checks["promptLeavesSpaceAndEscapeToSheet"] = !handleNextFilePromptKey(key(49, " "), sheet: sheet)
                && !handleNextFilePromptKey(key(53, "\u{1b}"), sheet: sheet)
            checks["promptIgnoresKeyRepeat"] = handleNextFilePromptKey(key(45, "n", repeatKey: true), sheet: sheet)
                && model.media == original
            checks["promptRequiresSheet"] = !handleNextFilePromptKey(key(45, "n"), sheet: nil)
            let handledNext = handleNextFilePromptKey(key(45, "n"), sheet: sheet)
            await waitForLoad(next)
            checks["promptNLoadsNextAndClearsPrompt"] = handledNext && model.media == next && model.loaded
                && !model.paused && !model.mpv.flag("pause")
                && model.nextFilePrompt == nil && preferences.nextFileBehavior == .ask
            let nextStart = model.mpv.number("time-pos") ?? 0
            try? await Task.sleep(nanoseconds: 500_000_000)
            checks["promptNActuallyAdvancesPlayback"] = !model.paused && !model.mpv.flag("pause")
                && (model.mpv.number("time-pos") ?? 0) > nextStart + 0.2
            checks["unrelatedSheetDoesNotNavigate"] = !handleNextFilePromptKey(key(35, "p"), sheet: sheet)
                && model.media == next
            model.nextFilePrompt = NextFilePrompt(current: next, next: next)
            let handledPrevious = handleNextFilePromptKey(key(35, "p"), sheet: sheet)
            // Reproduce a late keep-open pause before FILE_LOADED is handled.
            model.mpv.set("pause", "yes")
            await waitForLoad(original)
            checks["promptPLoadsPreviousAndClearsPrompt"] = handledPrevious && model.media == original && model.loaded
                && !model.paused && !model.mpv.flag("pause")
                && model.nextFilePrompt == nil && preferences.nextFileBehavior == .ask
            for attempt in 1...6 {
                let finished = await finish()
                let handled = handleNextFilePromptKey(key(45, "n"), sheet: sheet)
                await waitForLoad(next)
                let start = model.mpv.number("time-pos") ?? 0
                try? await Task.sleep(nanoseconds: 350_000_000)
                checks["repeatedEOFNavigationPlays-\(attempt)"] = finished && handled && model.media == next
                    && model.loaded && !model.paused && !model.mpv.flag("pause")
                    && (model.mpv.number("time-pos") ?? 0) > start + 0.1
                model.open(original)
                await waitForLoad(original)
            }
            checks["headlessKeepsWindowsHidden"] = !NSApp.windows.contains(where: { $0.isVisible })
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: ["nextFileChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
    }

    private func runNextFileSmokeTest() {
        model.volume = 0
        Task { @MainActor in
            func settle(_ seconds: Double = 0.1) async { try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000)) }
            @MainActor func waitForLoad(_ url: URL) async {
                for _ in 0..<40 {
                    if model.loaded && model.media == url && model.duration > 0 { return }
                    await settle()
                }
            }
            @MainActor func finish() async {
                let finishingMedia = model.media
                if !model.paused { model.togglePause() }
                model.seek(model.duration - 0.5)
                await settle(0.4)
                if model.paused { model.togglePause() }
                for _ in 0..<40 {
                    await settle()
                    if model.media != finishingMedia || model.nextFilePrompt != nil
                        || (model.paused && model.mpv.flag("eof-reached")) { break }
                }
                await settle(0.3)
            }
            let preferences = PlayerPreferences.shared
            let original = model.media!
            let next = original.deletingLastPathComponent().appendingPathComponent("Episode 2.mkv")
            await waitForLoad(original)
            var checks: [String: Bool] = [:]
            await finish()
            checks["defaultAsksAndHoldsCompletedFile"] = model.nextFilePrompt?.next == next && model.media == original
                && model.paused && abs(model.position - model.duration) < 0.001
            if !CommandLine.arguments.contains("--headless") {
                checks["promptSheetPresented"] = window.attachedSheet != nil
            }
            if let view = window.attachedSheet?.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                view.cacheDisplay(in: view.bounds, to: bitmap)
                try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: "/tmp/player-next-file-prompt.png"))
            }
            let firstPrompt = model.nextFilePrompt
            await settle(0.5)
            checks["eofPollingDoesNotRepeatPrompt"] = firstPrompt != nil && model.nextFilePrompt?.id == firstPrompt?.id
            if let prompt = model.nextFilePrompt { model.respondToNextFile(prompt, loadNext: false, remember: false) }
            await settle(0.3)
            checks["historyOnceDoesNotRememberOrReprompt"] = preferences.nextFileBehavior == .ask && model.media == nil
                && !model.loaded && model.paused && model.nextFilePrompt == nil && window.attachedSheet == nil
            let completed = RecordStore().load(for: original)
            checks["historyPreservesCompletedProgress"] = completed.duration > 0 && completed.position == completed.duration
            if let firstPrompt { model.respondToNextFile(firstPrompt, loadNext: true, remember: true) }
            checks["historyInvalidatesOldPrompt"] = model.media == nil && preferences.nextFileBehavior == .ask
            model.open(original); await waitForLoad(original); await finish()
            var record = PlaybackRecord(); record.position = 8; record.duration = 24
            _ = try? RecordStore().save(record, for: next)
            if let prompt = model.nextFilePrompt { model.respondToNextFile(prompt, loadNext: true, remember: false) }
            await waitForLoad(next)
            for _ in 0..<30 {
                if model.position >= 8 && !model.paused { break }
                await settle()
            }
            checks["loadOnceResumesWithoutRemembering"] = model.media == next && model.position >= 8
                && !model.paused && preferences.nextFileBehavior == .ask
            await finish()
            checks["lastFileDoesNotPromptOrWrap"] = model.media == next && model.nextFilePrompt == nil && model.paused

            model.open(original); await waitForLoad(original); await finish()
            let stalePrompt = model.nextFilePrompt
            model.seek(2)
            if let stalePrompt { model.respondToNextFile(stalePrompt, loadNext: true, remember: true) }
            checks["seekInvalidatesPromptAndDecision"] = stalePrompt != nil && model.nextFilePrompt == nil
                && model.media == original && preferences.nextFileBehavior == .ask
            await finish()
            let navigationPrompt = model.nextFilePrompt
            model.open(next); await waitForLoad(next)
            if let navigationPrompt { model.respondToNextFile(navigationPrompt, loadNext: false, remember: true) }
            checks["openingAnotherFileInvalidatesPrompt"] = navigationPrompt != nil && model.nextFilePrompt == nil
                && model.media == next && preferences.nextFileBehavior == .ask

            model.open(original); await waitForLoad(original); await finish()
            if let prompt = model.nextFilePrompt { model.respondToNextFile(prompt, loadNext: false, remember: true) }
            checks["rememberHistoryPersists"] = model.media == nil && preferences.nextFileBehavior == .history
                && PlayerPreferences(defaults: UserDefaults(suiteName: SmokeDefaults.shared)!).nextFileBehavior == .history
            model.open(original); await waitForLoad(original); await finish()
            checks["rememberedHistoryReturnsWithoutPrompt"] = model.media == nil && !model.loaded && model.nextFilePrompt == nil
            model.open(next); await waitForLoad(next); await finish()
            checks["rememberedHistoryAlsoHandlesLastFile"] = model.media == nil && !model.loaded && model.nextFilePrompt == nil
            preferences.nextFileBehavior = .never
            model.open(original); await waitForLoad(original); await finish()
            checks["neverStopsWithoutPrompt"] = model.media == original && model.paused && model.nextFilePrompt == nil
            preferences.nextFileBehavior = .ask
            await finish()
            checks["settingsCanRestorePrompt"] = model.nextFilePrompt != nil
            if let prompt = model.nextFilePrompt { model.respondToNextFile(prompt, loadNext: true, remember: true) }
            await waitForLoad(next)
            checks["rememberLoadPersists"] = model.media == next && preferences.nextFileBehavior == .always
                && PlayerPreferences(defaults: UserDefaults(suiteName: SmokeDefaults.shared)!).nextFileBehavior == .always
            model.open(original); await waitForLoad(original); await finish(); await waitForLoad(next)
            checks["alwaysAdvancesWithoutPrompt"] = model.media == next && !model.paused && model.nextFilePrompt == nil
            await finish()
            checks["alwaysStopsAtFolderEnd"] = model.media == next && model.paused && model.nextFilePrompt == nil
            preferences.resetPlayback()
            checks["resetRestoresPrompt"] = preferences.nextFileBehavior == .ask
            if CommandLine.arguments.contains("--headless") {
                checks["headlessKeepsWindowsHidden"] = !NSApp.windows.contains(where: { $0.isVisible })
            }
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: ["nextFileChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
    }

    private func runFeaturesSmokeTest() {
        model.volume = 0
        Task { @MainActor in
            func settle(_ seconds: Double = 0.4) async { try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000)) }
            let preferences = PlayerPreferences.shared
            preferences.resetPlayback(); preferences.resetSubtitles()
            defer { preferences.resetPlayback(); preferences.resetSubtitles() }
            await settle(4)
            let original = model.media!
            var checks: [String: Bool] = [:]
            model.volume = 37; model.toggleMute(); model.toggleMute()
            checks["unmuteRestoresVolume"] = model.volume == 37
            model.toggleMute()
            let reopened = try? PlayerModel(metadataEnabled: false)
            checks["mutedVolumeRestoredOnRelaunch"] = reopened?.volume == 0
            reopened?.toggleMute()
            checks["unmutedVolumeRestoredOnRelaunch"] = reopened?.volume == 37
            model.volume = 0
            preferences.subtitleSize = 52; preferences.subtitleOutline = 4; preferences.subtitlePosition = 80; preferences.subtitleBackground = 0.4
            await settle()
            checks["subtitleAppearanceAppliesLive"] = model.mpv.number("sub-font-size") == 52
                && model.mpv.number("sub-outline-size") == 4 && model.mpv.number("sub-pos") == 80
            checks["chaptersLoaded"] = model.chapters.count == 3 && model.chapters[1].title == "Middle"
            if !model.paused { model.togglePause() }
            model.seek(2); await settle(); model.navigateChapter(1); await settle()
            checks["nextChapterSeeks"] = abs(model.position - 8) < 0.2
            checks["chapterNavigationNamesDestination"] = model.indicator?.chapterName == "Middle"
            model.navigateChapter(-1); await settle()
            checks["previousChapterSeeks"] = model.position < 0.2
            checks["backwardChapterNamesDestination"] = model.indicator?.chapterName == "Opening"
            model.seek(10); await settle()
            checks["ordinarySeekShowsContainingChapter"] = model.indicator?.chapterName == "Middle"
            let before = model.mpv.number("time-pos") ?? 0
            model.stepFrame(backward: false); await settle()
            let after = model.mpv.number("time-pos") ?? 0
            checks["frameStepPausesAndAdvances"] = model.paused && after > before && after - before < 0.1
            model.stepFrame(backward: true); await settle()
            checks["frameBackSteps"] = model.paused && (model.mpv.number("time-pos") ?? 0) < after
            let provider = TimelinePreviewProvider()
            let first: NSImage? = await withCheckedContinuation { continuation in
                provider.request(media: original, time: 2) { continuation.resume(returning: $0) }
            }
            let second: NSImage? = await withCheckedContinuation { continuation in
                provider.request(media: original, time: 18) { continuation.resume(returning: $0) }
            }
            checks["thumbnailFramesDecoded"] = first != nil && second != nil && first?.tiffRepresentation != second?.tiffRepresentation
            if let track = model.subtitleTracks.first(where: { $0.codec == "ass" }) {
                do {
                    let source = try SubtitleFileExport.styledSource(media: original, track: track)
                    let output = try ASSExport.retime(source, sync: .init(offset: 1))
                    checks["embeddedASSExportKeepsStyles"] = output.contains("[V4+ Styles]") && output.contains("0:00:03.00")
                } catch { checks["embeddedASSExportKeepsStyles"] = false }
            } else { checks["embeddedASSExportKeepsStyles"] = false }
            let external = original.deletingLastPathComponent().appendingPathComponent("styled.ass")
            model.addSubtitle(external); await settle()
            checks["externalASSOffersStyledExport"] = model.canExportStyledSubtitles && !model.cues.isEmpty
            model.seek(model.duration - 0.25); model.togglePause(); await settle(0.9)
            checks["autoplayOffStopsAtEnd"] = model.media == original && model.paused && model.mpv.flag("eof-reached")
            let next = original.deletingLastPathComponent().appendingPathComponent("Episode 2.mkv")
            var record = PlaybackRecord(); record.position = 8; record.duration = 24
            _ = try? RecordStore().save(record, for: next)
            preferences.nextFileBehavior = .always
            model.seek(model.duration - 0.25); model.togglePause()
            // File loading and decoder startup vary; wait for observable playback
            // instead of assuming the next file will be ready after 1.5 seconds.
            for _ in 0..<30 {
                await settle(0.1)
                if model.media == next && model.position >= 8 && !model.paused { break }
            }
            let autoplayState: [String: Any] = ["file": model.media?.lastPathComponent ?? "none", "position": model.position,
                "paused": model.paused, "duration": model.duration, "eof": model.mpv.flag("eof-reached"),
                "savedNextPosition": RecordStore().load(for: next).position]
            checks["autoplayAdvancesAndResumesNext"] = model.media == next && model.position >= 8 && model.position < 11 && !model.paused
            model.seek(model.duration - 0.25)
            for _ in 0..<20 { await settle(0.1); if model.mpv.flag("eof-reached") { break } }
            await settle(0.3)
            checks["autoplayStopsAtFolderEnd"] = model.media == next && model.paused && model.mpv.flag("eof-reached")
                && abs(model.position - model.duration) < 0.001
            await captureLayouts("features")
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: ["featureChecks": checks, "autoplayResumeState": autoplayState], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
    }

    private func runSeekSmokeTest() {
        model.volume = 0; model.mpv.validateFrames = true
        Task { @MainActor in
            func settle(_ seconds: Double) async { try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000)) }
            @MainActor func trackMouse(for seconds: Double) {
                let deadline = Date().addingTimeInterval(seconds)
                while Date() < deadline { _ = RunLoop.current.run(mode: .eventTracking, before: deadline) }
            }
            await settle(4)
            if !model.paused { model.togglePause() }
            model.seek(20, showFeedback: false)
            await settle(0.5)
            var checks: [String: Bool] = [:]
            var backwardIcons = true, monotonic = true
            var previous = model.position
            for index in 0..<12 {
                NSApp.postEvent(testKey(code: 123, characters: "\u{f702}", isRepeat: index > 0), atStart: false)
                await settle(0.05)
                backwardIcons = backwardIcons && model.indicator?.symbol == "backward.fill"
                monotonic = monotonic && model.position <= previous + 0.05
                previous = model.position
            }
            await settle(0.4)
            checks["heldLeftAlwaysShowsBackwardIncludingAtStart"] = backwardIcons
            checks["heldLeftMovesMonotonicallyToStart"] = monotonic && model.position < 0.5
            checks["seekingPreservesPause"] = model.paused
            var forwardIcons = true
            for index in 0..<8 {
                NSApp.postEvent(testKey(code: 124, characters: "\u{f703}", isRepeat: index > 0), atStart: false)
                await settle(0.05)
                forwardIcons = forwardIcons && model.indicator?.symbol == "forward.fill"
            }
            await settle(0.4)
            checks["heldRightAlwaysShowsForwardIncludingAtEnd"] = forwardIcons && model.position > model.duration - 0.5
            model.seek(16, showFeedback: false)
            await settle(0.4)
            model.skip(-10); model.skip(10); model.skip(-10)
            checks["rapidDirectionChangesAccumulateLatestTarget"] = abs(model.position - 6) < 0.01 && model.indicator?.symbol == "backward.fill"
            await settle(0.5)
            checks["decoderLandsOnLatestTarget"] = abs((model.mpv.number("time-pos") ?? -99) - 6) < 0.3
            model.togglePause()
            for index in 0..<8 {
                NSApp.postEvent(testKey(code: 123, characters: "\u{f702}", isRepeat: index > 0), atStart: false)
                await settle(0.05)
                backwardIcons = backwardIcons && model.indicator?.symbol == "backward.fill"
            }
            await settle(0.7)
            checks["heldLeftDuringPlaybackKeepsBackwardIcon"] = backwardIcons
            checks["playbackContinuesAfterRelease"] = !model.paused && model.position > 0.1 && model.position < 3
            model.togglePause(); model.seek(8)
            await settle(0.4)
            checks["absoluteSeekStillWorks"] = abs(model.position - 8) < 0.3
            model.position = 3 // The timeline binding updates before its drag-completion seek.
            model.seek(3)
            checks["backwardTimelineDragShowsBackward"] = model.indicator?.symbol == "backward.fill"
            await settle(0.4)
            checks["timelineDragReachesTarget"] = abs((model.mpv.number("time-pos") ?? -99) - 3) < 0.3
            model.setScrubbing(true)
            let framesBeforeScrub = model.mpv.renderedFrames
            model.scrub(to: 7)
            await settle(0.25)
            checks["pausedScrubUpdatesVideoBeforeRelease"] = model.isSeeking && model.paused
                && abs((model.mpv.number("time-pos") ?? -99) - 7) < 0.3 && model.mpv.renderedFrames > framesBeforeScrub
            model.scrub(to: 11); model.scrub(to: 15); model.scrub(to: 9)
            // A native slider runs the event-tracking run loop until the mouse is released.
            let framesBeforeTracking = model.mpv.renderedFrames
            trackMouse(for: 0.35)
            checks["scrubCoalescesToLatestPositionWhileTracking"] = model.isSeeking && abs(model.position - 9) < 0.01
                && abs((model.mpv.number("time-pos") ?? -99) - 9) < 0.3
            checks["videoRendersDuringMouseTracking"] = model.mpv.renderedFrames > framesBeforeTracking
            model.scrub(to: 12); model.scrub(to: 14.25)
            model.setScrubbing(false)
            await settle(0.4)
            checks["scrubReleaseCommitsExactFinalPosition"] = !model.isSeeking && model.paused
                && abs((model.mpv.number("time-pos") ?? -99) - 14.25) < 0.15
            model.togglePause()
            model.setScrubbing(true); model.scrub(to: 5)
            await settle(0.3)
            checks["playingScrubPausesButUpdatesPreview"] = model.paused && model.isSeeking
                && abs((model.mpv.number("time-pos") ?? -99) - 5) < 0.15
            let heldPosition = model.mpv.number("time-pos") ?? -99
            await settle(0.6)
            checks["holdingSliderKeepsVideoStill"] = model.mpv.flag("pause")
                && abs((model.mpv.number("time-pos") ?? -99) - heldPosition) < 0.05
            model.scrub(to: 10); model.setScrubbing(false)
            await settle(0.8)
            checks["scrubReleasePreservesPlayback"] = !model.paused && model.position > 10 && model.position < 11.5
            await captureLayouts("timeline")
            let result = ["seekChecks": checks]
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
    }

    private func runTranscriptSmokeTest() {
        model.volume = 0; model.showSubtitles = true
        Task { @MainActor in
            func settle(_ seconds: Double = 0.4) async { try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000)) }
            @MainActor func scrollView(in view: NSView?) -> NSScrollView? {
                if view?.identifier?.rawValue == "subtitle.transcript-scroll-observer" { return view?.enclosingScrollView }
                for child in view?.subviews ?? [] { if let scroll = scrollView(in: child) { return scroll } }
                return nil
            }
            await settle(4)
            var checks: [String: Bool] = [:]
            model.togglePause(); model.seek(2.5)
            await settle()
            checks["highlightsFirstCue"] = model.currentCueID == 0
            model.seek(7.8); model.togglePause()
            await settle(0.7)
            checks["playbackAdvancesHighlight"] = model.currentCueID == 1 && !model.paused
            model.togglePause()
            model.selectedCueID = 0
            model.seek(8.5)
            await settle()
            checks["seekUpdatesHighlightWithoutChangingSelection"] = model.currentCueID == 1 && model.selectedCueID == 0
            model.seek(6)
            await settle()
            checks["gapRetainsPreviousHighlight"] = model.currentCueID == 0
            model.nudge(0.5); model.seek(8.25)
            await settle()
            checks["highlightRespectsDelay"] = model.currentCueID == 0
            model.seek(8.75)
            await settle()
            checks["delayedCueBecomesActive"] = model.currentCueID == 1

            model.isSeeking = true; model.sync = SubtitleSync()
            model.cues = (0..<1_000).map { SubtitleCue(id: $0, start: Double($0) / 50, end: Double($0) / 50 + 0.019,
                text: "<i>Subtitle line number \($0)</i> with text to browse and search.") }
            model.position = 0.005
            await settle()
            model.position = 12.005
            await settle(0.7)
            let scroll = scrollView(in: window.contentView)
            let followedY = scroll?.documentVisibleRect.minY ?? 0
            checks["followsCurrentCueInLongTranscript"] = model.currentCueID == 600 && followedY > 1_000
            if let path = ProcessInfo.processInfo.environment["PLAYER_TRANSCRIPT_SCREENSHOT"],
               let view = window.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                view.cacheDisplay(in: view.bounds, to: bitmap)
                try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
            }
            if let scroll { NotificationCenter.default.post(name: NSScrollView.willStartLiveScrollNotification, object: scroll) }
            model.position = 18.005
            await settle()
            checks["manualBrowsingPausesFollowing"] = model.currentCueID == 900
                && abs((scroll?.documentVisibleRect.minY ?? -999) - followedY) < 1

            model.search = "number 42"
            let expected = Subtitles.search(model.cues, query: model.search)
            checks["cachedSearchMatchesResults"] = model.filteredCues == expected && !expected.isEmpty
            let start = Date()
            var uncachedCount = 0
            for _ in 0..<30 { uncachedCount += Subtitles.search(model.cues, query: model.search).count }
            let uncachedSeconds = Date().timeIntervalSince(start)
            let cachedStart = Date()
            var cachedCount = 0
            for _ in 0..<30 { cachedCount += model.filteredCues.count }
            let cachedSeconds = Date().timeIntervalSince(cachedStart)
            checks["cachedSearchMatchesRepeatedWork"] = cachedCount == uncachedCount
            model.search = ""
            model.showSubtitles = false
            await settle(0.35)
            model.showSubtitles = true
            await settle(0.7)
            checks["reopeningPanelFollowsCurrentCue"] = (scrollView(in: window.contentView)?.documentVisibleRect.minY ?? 0) > followedY + 1_000
            print("Transcript reopen: before=\(followedY) after=\(scrollView(in: window.contentView)?.documentVisibleRect.minY ?? -1) progress=\(model.subtitlePanelVisibility.progress)")
            let environment = ProcessInfo.processInfo.environment
            if let path = environment["PLAYER_TRANSCRIPT_FILE"] {
                model.addSubtitle(URL(fileURLWithPath: path))
                await settle(1)
                checks["externalFileLoadsEveryExpectedCue"] = model.cues.count == Int(environment["PLAYER_TRANSCRIPT_EXPECTED_CUES"] ?? "")
                model.position = Double(environment["PLAYER_TRANSCRIPT_POSITION"] ?? "") ?? 0
                await settle()
                checks["externalFileHighlightsExpectedText"] = model.cues.first(where: { $0.id == model.currentCueID })?.plainText
                    == environment["PLAYER_TRANSCRIPT_EXPECTED_TEXT"]
                await captureLayouts("subtitle-file")
            }
            model.isSeeking = false
            let result: [String: Any] = ["transcriptChecks": checks,
                "searchBenchmark": ["uncachedSeconds": uncachedSeconds, "cachedSeconds": cachedSeconds, "iterations": 30, "cues": 1000]]
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
    }

    private func runHistorySmokeTest(relaunch: Bool) {
        model.volume = 0
        Task { @MainActor in
            func settle(_ seconds: Double = 1) async { try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000)) }
            let output = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"]!
            var checks: [String: Bool] = [:]
            if relaunch {
                await settle()
                if let data = try? Data(contentsOf: URL(fileURLWithPath: output)),
                   let result = try? JSONSerialization.jsonObject(with: data) as? [String: [String: Bool]] {
                    checks = result["historyChecks"] ?? [:]
                }
                checks["homeShowsHistoryAfterRelaunch"] = model.media == nil && model.history.count == 2
                checks["historySearchFocusedAfterRelaunch"] = window.firstResponder is NSTextView
                await captureLayouts("history")
                if CommandLine.arguments.contains("--headless"),
                   let directory = ProcessInfo.processInfo.environment["PLAYER_HEADLESS_LAYOUT_DIR"] {
                    let preferences = PlayerPreferences.shared
                    let originalSkin = preferences.skin, originalAppearance = preferences.appearance
                    let originalAccent = preferences.accentHex, originalBackgrounds = preferences.backgroundOverrides
                    // Keep the same view and window dimensions while changing colors.
                    for (name, appearance, skin, color) in [("light-red", "Light", "Paper", "FF0033"),
                                                             ("dark-green", "Dark", "Mineral", "30D158")] {
                        preferences.skin = skin; preferences.appearance = appearance; preferences.accentHex = color
                        await settle(0.3)
                        if let view = window.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                            view.cacheDisplay(in: view.bounds, to: bitmap)
                            try? bitmap.representation(using: .png, properties: [:])?.write(
                                to: URL(fileURLWithPath: directory).appendingPathComponent("history-\(name).png"))
                        }
                    }
                    preferences.skin = originalSkin; preferences.appearance = originalAppearance
                    preferences.accentHex = originalAccent; preferences.backgroundOverrides = originalBackgrounds
                    await settle(0.3)
                }
                if ProcessInfo.processInfo.environment["PLAYER_TVMAZE_STUB"] != nil {
                    TVmazeSmokeStub.install()
                    let preferences = PlayerPreferences.shared
                    preferences.onlineHistoryThumbnails = true; preferences.tvmazeEpisodeDetails = true
                    preferences.tvmazeSeasonProgress = true; preferences.tvmazeMissingEpisodes = true
                    preferences.tvmazeSeriesDetails = true; preferences.tvmazeCast = true
                    preferences.tvmazeMatchesChanged()
                    await settle(1.5)
                    if let path = ProcessInfo.processInfo.environment["PLAYER_TVMAZE_DETAILS_SCREENSHOT"] {
                        let host = NSHostingView(rootView: TVmazeDetailsView(query: TVmazeQuery(title: "Northern Lights", season: 2, episode: 4),
                                                                             preferences: preferences, pinned: true)
                            .background(preferences.surface).environment(\.colorScheme, preferences.colorScheme))
                        host.frame = NSRect(origin: .zero, size: host.fittingSize)
                        let popup = NSWindow(contentRect: host.frame, styleMask: .borderless, backing: .buffered, defer: false)
                        popup.contentView = host
                        await settle(1.5)
                        host.frame = NSRect(origin: .zero, size: host.fittingSize)
                        host.layoutSubtreeIfNeeded()
                        if let bitmap = host.bitmapImageRepForCachingDisplay(in: host.bounds) {
                            host.cacheDisplay(in: host.bounds, to: bitmap)
                            try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
                        }
                        popup.contentView = nil
                    }
                }
                if let path = ProcessInfo.processInfo.environment["PLAYER_HISTORY_SCREENSHOT"],
                   let view = window.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                    view.cacheDisplay(in: view.bounds, to: bitmap)
                    try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
                }
                if let previous = model.history.last {
                    if CommandLine.arguments.contains("--headless") {
                        checks.merge(await historyArtworkChecks(entry: previous)) { _, updated in updated }
                    }
                    if let folder = PlaybackHistoryFolder.groups(in: model.history, query: "").first {
                        let probe = HistoryCardSmokeProbe(window: window)
                        let earlierFile = "file.\(previous.url.path)", filesButton = "files.\(folder.lastPlayed.id)"
                        let unplayed = folder.id.appendingPathComponent("Northern.Lights.S02E05.mkv")
                        let openInFinder = model.revealFolder
                        var finderFolder: URL?
                        model.revealFolder = { finderFolder = $0; return true }
                        probe.click("finder.\(folder.lastPlayed.id)")
                        checks["cardPathOpensItsFolderInFinder"] = finderFolder == folder.id
                        model.revealFolder = openInFinder
                        checks["folderFilesInitiallyCollapsed"] = probe.find(filesButton) != nil && probe.find(earlierFile) == nil
                        probe.click(filesButton)
                        await settle(0.3)
                        checks["seeFilesShowsEarlierEpisode"] = probe.find(earlierFile) != nil
                        checks["seeFilesIncludesUnplayedEpisodeWithoutRecordingIt"] = probe.find("file.\(unplayed.path)") != nil
                            && !model.history.contains { $0.url == unplayed }
                        await captureLayouts("history-expanded")
                        if CommandLine.arguments.contains("--headless"), ProcessInfo.processInfo.environment["PLAYER_HEADLESS_LAYOUT_DIR"] != nil {
                            let preferences = PlayerPreferences.shared
                            let savedAppearance = preferences.appearance
                            preferences.appearance = "Light"
                            await captureLayouts("history-expanded-light")
                            preferences.appearance = savedAppearance
                            await settle(0.2)
                        }
                        probe.click(filesButton)
                        await settle(0.3)
                        checks["hideFilesCollapsesCard"] = probe.find(filesButton) != nil && probe.find(earlierFile) == nil
                        probe.click("Continue Watching.\(folder.lastPlayed.id)")
                        await settle(1.5)
                        checks["folderResumesLatestFile"] = model.media == folder.lastPlayed.url && !model.paused
                            && model.position >= 9.9 && model.position < 13
                        model.showHistory()
                    } else { checks["folderResumesLatestFile"] = false }
                    model.openHistory(previous)
                    await settle(1.5)
                    checks["historyClickResumes"] = model.media == previous.url && model.mpv.path == previous.url.path
                        && model.position >= 5.9 && model.position < 9
                    checks["historyClickRestoresSync"] = abs(model.sync.offset - 0.4) < 0.001 && abs(model.audioDelay - 0.2) < 0.001
                    if ProcessInfo.processInfo.environment["PLAYER_UI_SCREENSHOT_DIR"] != nil {
                        await captureLayouts("playback")
                        model.showSubtitles = true
                        await captureLayouts("playback-timing")
                        model.showSubtitles = false
                    }
                    model.showHistory()
                    checks["replayingDoesNotDuplicateHistory"] = model.history.count == 2 && model.history.first?.id == previous.id
                    model.removeHistory(previous)
                    checks["removeFromHistory"] = model.history.count == 1 && !model.history.contains(where: { $0.id == previous.id })
                    if let latest = model.history.first {
                        let probe = HistoryCardSmokeProbe(window: window)
                        let unplayed = latest.url.deletingLastPathComponent().appendingPathComponent("Northern.Lights.S02E05.mkv")
                        await settle(0.3)
                        probe.click("files.\(latest.id)")
                        await settle(0.4)
                        probe.click("file.\(unplayed.path)")
                        await settle(1)
                        checks["unplayedFolderRowStartsPlayback"] = model.loaded && model.media == unplayed && !model.paused
                        model.showHistory()
                        await settle(0.3)
                        if let folderEntry = model.history.first {
                            probe.click("removeFolder.\(folderEntry.id)")
                            await settle(0.2)
                            checks["cardTrashRemovesTheWholeFolder"] = model.history.isEmpty && FileManager.default.fileExists(atPath: unplayed.path)
                            model.open(unplayed)
                            await settle(0.5)
                            model.showHistory()
                        }
                    }
                    let hadHistory = !model.history.isEmpty
                    model.clearHistory()
                    checks["clearHistoryKeepsMediaAndProgress"] = hadHistory && model.history.isEmpty
                        && FileManager.default.fileExists(atPath: previous.url.path)
                        && RecordStore().load(for: previous.url).position >= 5.9
                    await captureLayouts("empty")
                    if CommandLine.arguments.contains("--headless"),
                       ProcessInfo.processInfo.environment["PLAYER_HEADLESS_LAYOUT_DIR"] != nil,
                       let historyPath = ProcessInfo.processInfo.environment["PLAYER_HISTORY_FILE"] {
                        // Render a completed file using only the isolated test history.
                        let store = PlaybackHistoryStore(file: URL(fileURLWithPath: historyPath))
                        try? store.recordOpened(previous.url, position: 24, duration: 24)
                        model.showHistory()
                        await captureLayouts("history-all-watched")
                    }
                } else { checks["historyClickResumes"] = false }
            } else {
                await settle(4)
                let original = model.media!
                checks["onlyPlayedFilesAreRecorded"] = model.history.count == 1 && model.history.first?.url == original
                model.togglePause(); model.seek(6); model.nudge(0.4); model.nudgeAudio(0.2)
                await settle(0.3)
                model.showHistory()
                await settle(0.3)
                checks["homeStopsPlayback"] = model.media == nil && model.paused && model.mpv.flag("idle-active")
                checks["historySearchFocusedOnReturn"] = window.firstResponder is NSTextView
                checks["homeShowsSavedProgress"] = abs((model.history.first?.position ?? -99) - 6) < 0.25
                let next = original.deletingLastPathComponent().appendingPathComponent("Northern.Lights.S02E04.mkv")
                model.open(next)
                await settle()
                model.togglePause(); model.seek(10)
                await settle(0.3)
                model.showHistory()
                checks["historyOrdersMostRecentFirst"] = model.history.map(\.url) == [next, original]
                checks["secondFileProgressSaved"] = abs((model.history.first?.position ?? -99) - 10) < 0.25
            }
            if CommandLine.arguments.contains("--headless") {
                checks["historyTestShowsNoWindows"] = NSApp.windows.allSatisfy { !$0.isVisible }
            }
            if let data = try? JSONSerialization.data(withJSONObject: ["historyChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: output))
            }
            NSApp.terminate(nil)
        }
    }

    @MainActor private func captureLayouts(_ name: String) async {
        let environment = ProcessInfo.processInfo.environment
        let headlessDirectory = CommandLine.arguments.contains("--headless") ? environment["PLAYER_HEADLESS_LAYOUT_DIR"] : nil
        guard let directory = headlessDirectory ?? environment["PLAYER_UI_SCREENSHOT_DIR"] else { return }
        let folder = URL(fileURLWithPath: directory)
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let original = window.frame
        for (size, suffix) in [(NSSize(width: 1120, height: 740), "regular"), (NSSize(width: 800, height: 540), "compact")] {
            window.setContentSize(size)
            try? await Task.sleep(nanoseconds: 250_000_000)
            if let view = window.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                view.cacheDisplay(in: view.bounds, to: bitmap)
                try? bitmap.representation(using: .png, properties: [:])?.write(to: folder.appendingPathComponent("\(name)-\(suffix).png"))
            }
        }
        window.setFrame(original, display: true)
    }

    private func runSyncSmokeTest() {
        model.volume = 0
        Task { @MainActor in
            func settle(_ seconds: Double = 0.25) async {
                try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
            }
            await settle(4)
            var checks: [String: Bool] = [:]
            let original = model.media!
            model.togglePause(); model.seek(6)
            model.chooseAudio(model.audioTracks.first?.id ?? -1)
            model.chooseSubtitle(model.subtitleTracks.first?.id ?? 0)
            let firstAudio = model.selectedAudioID
            NSApp.postEvent(testKey(code: 30, characters: "]"), atStart: false)
            await settle()
            checks["plainRightAdjustsOnlySubtitles"] = abs(model.sync.offset - 0.1) < 0.001 && model.audioDelay == 0
            NSApp.postEvent(testKey(code: 33, characters: "{", modifiers: .shift), atStart: false)
            await settle()
            checks["shiftLeftMakesAudioEarlier"] = abs(model.audioDelay + 0.1) < 0.001
                && abs((model.mpv.number("audio-delay") ?? -99) + 0.1) < 0.001
                && abs(model.sync.offset - 0.1) < 0.001
            NSApp.postEvent(testKey(code: 30, characters: "}", modifiers: .shift), atStart: false)
            NSApp.postEvent(testKey(code: 30, characters: "}", modifiers: .shift), atStart: false)
            await settle()
            checks["shiftRightMakesAudioLater"] = abs(model.audioDelay - 0.1) < 0.001
                && abs((model.mpv.number("audio-delay") ?? -99) - 0.1) < 0.001
                && abs(model.sync.offset - 0.1) < 0.001
            checks["audioSyncIndicator"] = model.indicator?.text == "Audio +0.10 s"
            NSApp.postEvent(testKey(code: 33, characters: "["), atStart: false)
            await settle()
            checks["plainLeftAdjustsOnlySubtitles"] = abs(model.sync.offset) < 0.001 && abs(model.audioDelay - 0.1) < 0.001
            NSApp.postEvent(testKey(code: 0, characters: "a"), atStart: false)
            await settle()
            let secondAudio = model.selectedAudioID
            checks["audioTimingIsPerTrack"] = secondAudio != firstAudio && model.audioDelay == 0
            model.nudgeAudio(-0.2)
            model.chooseAudio(firstAudio)
            checks["audioTrackRestoresTiming"] = abs(model.audioDelay - 0.1) < 0.001
            model.resetAudioSync()
            checks["resetAudioTiming"] = model.audioDelay == 0 && model.mpv.number("audio-delay") == 0
            model.chooseAudio(secondAudio)
            model.open(original)
            await settle(1.5)
            checks["reopenRestoresAudioSelectionAndTiming"] = model.selectedAudioID == secondAudio
                && abs(model.audioDelay + 0.2) < 0.001 && abs((model.mpv.number("audio-delay") ?? -99) + 0.2) < 0.001
            checks["reopenStillResumesPlayback"] = model.position >= 5.9 && model.position < 9
            let saved = RecordStore().load(for: original)
            checks["audioTimingSavedWithFile"] = saved.audioDelayByTrack.values.contains(-0.2)
            let output = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"] ?? "/tmp/player-sync.json"
            if let data = try? JSONSerialization.data(withJSONObject: ["syncChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: output))
            }
            if CommandLine.arguments.contains("--headless") { NSApp.terminate(nil) }
            else { NSApp.postEvent(testKey(code: 13, characters: "w", modifiers: .command), atStart: false) }
        }
    }

    private func runFolderSmokeTest() {
        model.volume = 0
        Task { @MainActor in
            func settle(_ seconds: Double = 1) async {
                try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
            }
            await settle(4)
            var checks: [String: Bool] = [:]
            let original = model.media!
            checks["folderLoadedInNaturalOrder"] = model.folderQueue?.files.map(\.lastPathComponent)
                == ["Episode 1.mkv", "Episode 2.mkv", "Episode 10.mkv"]
            model.togglePause(); model.seek(6); model.nudge(0.4); model.nudgeAudio(0.2)
            await settle(0.3)
            _ = NSApp.mainMenu?.performKeyEquivalent(with: testKey(code: 3, characters: "f", modifiers: .command))
            await settle(1.5)
            NSApp.postEvent(testKey(code: 45, characters: "n"), atStart: false)
            await settle()
            checks["nextKeyOpensNextFile"] = model.media?.lastPathComponent == "Episode 10.mkv"
                && model.mpv.path == model.media?.path && model.duration > 0
            checks["switchKeepsFullscreen"] = model.isFullscreen && window.styleMask.contains(.fullScreen)
            checks["nextFileIndicator"] = model.indicator?.text.contains("Episode 10.mkv") == true
            checks["outgoingProgressSaved"] = abs(RecordStore().load(for: original).position - 6) < 0.25
            checks["subtitleTimingDoesNotLeak"] = abs(model.sync.offset) < 0.001
            checks["audioTimingDoesNotLeak"] = abs(model.audioDelay) < 0.001 && model.mpv.number("audio-delay") == 0
            NSApp.postEvent(testKey(code: 45, characters: "n"), atStart: false)
            await settle(0.2)
            checks["lastFileDoesNotWrap"] = model.media?.lastPathComponent == "Episode 10.mkv"
                && model.indicator?.text == "Last file in this folder"
            NSApp.postEvent(testKey(code: 35, characters: "p"), atStart: false)
            await settle()
            checks["previousKeyRestoresFile"] = model.media == original && model.mpv.path == original.path
            checks["previousFileResumes"] = model.position >= 5.9 && model.position < 9
            checks["previousFileRestoresSubtitleTiming"] = abs(model.sync.offset - 0.4) < 0.001
            checks["previousFileRestoresAudioTiming"] = abs(model.audioDelay - 0.2) < 0.001
                && abs((model.mpv.number("audio-delay") ?? -99) - 0.2) < 0.001
            NSApp.postEvent(testKey(code: 35, characters: "p"), atStart: false)
            await settle()
            checks["previousKeyReachesFirstFile"] = model.media?.lastPathComponent == "Episode 1.mkv"
            NSApp.postEvent(testKey(code: 35, characters: "p"), atStart: false)
            await settle(0.2)
            checks["firstFileDoesNotWrap"] = model.media?.lastPathComponent == "Episode 1.mkv"
                && model.indicator?.text == "First file in this folder"
            NSApp.postEvent(testKey(code: 45, characters: "n"), atStart: false)
            NSApp.postEvent(testKey(code: 45, characters: "n"), atStart: false)
            await settle()
            checks["rapidNavigationSettlesOnLatestFile"] = model.media?.lastPathComponent == "Episode 10.mkv"
                && model.mpv.path == model.media?.path && model.duration > 0
            let output = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"] ?? "/tmp/player-folder.json"
            if let data = try? JSONSerialization.data(withJSONObject: ["folderChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: output))
            }
            // Quit directly: a posted Cmd+W only closes the window while Player is
            // the active app, and a hidden window never becomes key. The
            // interaction test covers Cmd+W itself.
            NSApp.terminate(nil)
        }
    }

    private func runBookmarksSmokeTest() {
        model.volume = 0
        Task { @MainActor in
            func settle(_ seconds: Double = 0.25) async {
                try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
            }
            await settle(4)
            var checks: [String: Bool] = [:]
            let original = model.media!
            checks["loaded"] = model.loaded
            checks["startsEmpty"] = model.bookmarks.isEmpty
            model.togglePause()
            model.navigateBookmark(1)
            checks["emptyFeedback"] = model.indicator?.text == "No bookmarks"
            model.seek(6, showFeedback: false)
            window.makeFirstResponder(nil)
            NSApp.postEvent(testKey(code: 11, characters: "b"), atStart: false)
            await settle()
            checks["bBookmarksCurrentTime"] = model.bookmarks.count == 1 && abs((model.bookmarks.first ?? -1) - 6) < 0.1
                && model.indicator?.text.hasPrefix("Bookmarked") == true
            model.addBookmark(at: 6)
            checks["duplicatesIgnored"] = model.bookmarks.count == 1
            model.addBookmark(at: 12); model.addBookmark(at: 2)
            checks["bookmarksSorted"] = model.bookmarks.count == 3 && model.bookmarks == model.bookmarks.sorted()
            checks["addingTimeDoesNotSeek"] = abs(model.position - 6) < 0.1 && model.paused
            if let capture = ProcessInfo.processInfo.environment["PLAYER_BOOKMARK_SCREENSHOT"] {
                await settle()
                if let view = window.contentView {
                    view.layoutSubtreeIfNeeded()
                    view.effectiveAppearance.performAsCurrentDrawingAppearance {
                        if let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                            view.cacheDisplay(in: view.bounds, to: bitmap)
                            try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: capture))
                        }
                    }
                }
            }
            let before = model.bookmarks
            for invalid in [-1, Double.nan, Double.infinity, model.duration + 1] { model.addBookmark(at: invalid) }
            checks["invalidTimesRejected"] = model.bookmarks == before
            NSApp.postEvent(testKey(code: 45, characters: "N", modifiers: .shift), atStart: false)
            await settle()
            checks["shiftNSeeksNextBookmark"] = abs(model.position - 12) < 0.1 && model.media == original && model.paused
            model.togglePause()
            await settle(0.6)
            NSApp.postEvent(testKey(code: 35, characters: "P", modifiers: .shift), atStart: false)
            await settle()
            model.togglePause()
            checks["shiftPSeeksPreviousBookmarkDuringPlayback"] = model.position >= 5.9 && model.position < 7 && model.media == original
            model.navigateBookmark(-1); model.navigateBookmark(-1)
            checks["previousDoesNotWrap"] = abs(model.position - 2) < 0.1 && model.indicator?.text == "No previous bookmark"
            model.navigateBookmark(1); model.navigateBookmark(1); model.navigateBookmark(1)
            checks["rapidNavigationAndLastBoundary"] = model.position == 12 && model.indicator?.text == "No next bookmark"
            // The fixture's second subtitle line is on screen from 0:08 to 0:12.
            model.addBookmark(at: 9)
            func label(_ time: Double) -> String? { model.bookmarkList.items.first(where: { $0.time == time })?.label }
            checks["subtitleLineLabelsBookmark"] = label(9) == "Match this line to the moment you hear it." && label(6) == nil
            await settle()
            model.navigateBookmark(-1)
            checks["previousReachesNearbyBookmark"] = abs(model.position - 9) < 0.1
            model.seek(10.5, showFeedback: false)
            model.navigateBookmark(-1)
            checks["previousReturnsToBookmarkJustBehind"] = abs(model.position - 9) < 0.1
            await settle()
            NSApp.postEvent(testKey(code: 11, characters: "B", modifiers: .shift), atStart: false)
            await settle()
            checks["shiftBRemovesNearestBookmark"] = model.bookmarks == [2, 6, 12]
                && model.indicator?.text.hasPrefix("Removed bookmark") == true
            model.restoreRemovedBookmarks()
            checks["removedBookmarkCanBeRestored"] = model.bookmarks == [2, 6, 9, 12] && label(9) != nil && model.removedBookmarks.isEmpty
            model.removeBookmark(at: 9)
            model.addBookmark(at: 9, label: "  My\n note ")
            checks["typedLabelWins"] = label(9) == "My note"
            model.addBookmark(at: 9, label: "Renamed")
            checks["typedLabelRenamesExisting"] = model.bookmarks == [2, 6, 9, 12] && label(9) == "Renamed"
            if let bookmark = model.bookmarkList.items.first(where: { $0.time == 9 }) {
                model.editBookmark(bookmark, time: 9.5, label: "")
            }
            checks["editingMovesAndClearsLabel"] = model.bookmarks == [2, 6, 9.5, 12] && label(9.5) == nil
            model.addBookmark(at: 9.7)
            checks["sameSecondShowsTenths"] = model.bookmarkClock(9.5) == "0:09.5" && model.bookmarkClock(9.7) == "0:09.7"
                && model.bookmarkClock(6) == "0:06"
            model.removeBookmark(at: 9.5); model.removeBookmark(at: 9.7)
            checks["bookmarksSaveWithTheFile"] = RecordStore().load(for: original).bookmarks.map(\.time) == [2, 6, 12]
            func timeline(_ view: NSView?) -> TimelineSlider? {
                guard let view else { return nil }
                return view as? TimelineSlider ?? view.subviews.compactMap { timeline($0) }.first
            }
            window.contentView?.layoutSubtreeIfNeeded()
            if let slider = timeline(window.contentView), let cell = slider.cell as? PlayerSliderCell, slider.maxValue > 0 {
                let track = cell.paintedTrackRect(flipped: slider.isFlipped)
                func menu(at time: Double) -> NSMenu? {
                    let point = slider.convert(NSPoint(x: track.minX + track.width * time / slider.maxValue, y: track.midY), to: nil)
                    return NSEvent.mouseEvent(with: .rightMouseDown, location: point, modifierFlags: [], timestamp: 0,
                                              windowNumber: window.windowNumber, context: nil, eventNumber: 0, clickCount: 1, pressure: 1)
                        .flatMap { slider.menu(for: $0) }
                }
                checks["markerMenuOffersJumpEditRemove"] = menu(at: 6)?.items.map(\.title) == ["Go to Bookmark 0:06", "Edit Bookmark…", "Remove Bookmark"]
                checks["timelineMenuAddsBookmark"] = menu(at: 18.5)?.items.map(\.title) == ["Bookmark 0:18"]
                menu(at: 6)?.performActionForItem(at: 2)
                checks["markerMenuRemoves"] = model.bookmarks == [2, 12]
                model.restoreRemovedBookmarks()
                menu(at: 6)?.performActionForItem(at: 0)
                checks["markerMenuJumps"] = abs(model.position - 6) < 0.1
                checks["timelineDescribesBookmarksForVoiceOver"] = slider.accessibilityHelp()?.contains("Bookmarks at 0:02") == true
            } else { checks["timelineFound"] = false }
            model.seek(7, showFeedback: false)
            checks["clipRangeUsesSurroundingBookmarks"] = model.bookmarkClipRange.map { $0.start == 6 && $0.end == 12 } == true
            model.clipBetweenBookmarks()
            checks["clipOpensBetweenBookmarks"] = model.showClipExport && model.clipStart == 6 && model.clipEnd == 12
            model.showClipExport = false
            await settle()
            let playbackMenu = NSApp.mainMenu?.items.first(where: { $0.title == "Playback" })?.submenu
            let inputItem = playbackMenu?.items.first(where: { $0.action == #selector(bookmarkTime) })
            checks["commandBMenuAvailable"] = inputItem?.keyEquivalent == "b"
                && inputItem?.keyEquivalentModifierMask == [.command] && inputItem.map(validateMenuItem) == true
            let editor = NSTextView(frame: NSRect(x: 0, y: 0, width: 100, height: 30))
            window.contentView?.addSubview(editor); window.makeFirstResponder(editor)
            NSApp.postEvent(testKey(code: 11, characters: "b"), atStart: false)
            await settle()
            checks["typingDoesNotBookmark"] = model.bookmarks == before
            window.makeFirstResponder(nil); editor.removeFromSuperview()
            let duration = model.duration
            model.addBookmark(at: 0); model.addBookmark(at: duration)
            checks["startAndEndAllowed"] = model.bookmarks.first == 0 && model.bookmarks.last == duration
            model.open(original.deletingLastPathComponent().appendingPathComponent("Another episode.mkv"))
            checks["switchingMediaShowsOnlyItsOwnBookmarks"] = model.bookmarks.isEmpty && model.media != original
            await settle(1)
            model.addBookmark(at: 4)
            checks["newMediaCanBeBookmarked"] = model.bookmarks == [4]
            model.open(original, at: 12)
            await settle(1.5)
            checks["returningRestoresBookmarks"] = model.loaded && model.bookmarks == [0, 2, 6, 12, duration]
            checks["opensAtRequestedBookmark"] = model.position >= 11.9 && model.position < 14.5
            model.open(original)
            checks["reopeningTheSameFileKeepsBookmarks"] = model.bookmarks == [0, 2, 6, 12, duration]
            await settle(1)
            model.removeAllBookmarks()
            checks["removeAllClears"] = model.bookmarks.isEmpty && RecordStore().load(for: original).bookmarks.isEmpty
            model.restoreRemovedBookmarks()
            checks["removeAllCanBeRestored"] = model.bookmarks == [0, 2, 6, 12, duration]
                && RecordStore().load(for: original).bookmarks.count == 5
            model.showHistory()
            checks["historyClearsBookmarks"] = model.bookmarks.isEmpty
            model.addBookmark(at: 1)
            checks["unloadedMediaCannotBeBookmarked"] = model.bookmarks.isEmpty
            checks["headlessKeepsWindowsHidden"] = !NSApp.windows.contains(where: { $0.isVisible })
            let output = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"]!
            if let data = try? JSONSerialization.data(withJSONObject: ["bookmarkChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: output))
            }
            NSApp.terminate(nil)
        }
    }

    private func runInteractionSmokeTest() {
        model.volume = 0; model.showSubtitles = true
        DispatchQueue.main.asyncAfter(deadline: .now() + 4) { [self] in
            var checks: [String: Bool] = [:]
            checks["loaded"] = model.duration > 0
            checks["noAutomaticPlaybackIndicator"] = model.indicator == nil
            model.togglePause()
            checks["pauseIndicator"] = model.indicator?.text == "Paused"
            model.togglePause()
            checks["playIndicator"] = model.indicator?.text == "Playing"
            model.togglePause()
            model.volume = 35
            checks["volumeIndicator"] = model.indicator?.text == "Volume 35%" && model.indicator?.progress == 0.35
            model.volume = 0
            checks["muteIndicator"] = model.indicator?.text == "Muted"
            model.seek(6)
            checks["seekIndicator"] = model.indicator?.text.hasPrefix("0:06 / ") == true
            let firstAudio = model.audioTracks.first?.id ?? -1
            let secondAudio = model.audioTracks.dropFirst().first?.id ?? -1
            let firstSubtitle = model.subtitleTracks.first?.id ?? -1
            let secondSubtitle = model.subtitleTracks.dropFirst().first?.id ?? -1
            checks["multipleTracksAvailable"] = model.audioTracks.count == 2 && model.subtitleTracks.count == 2
            model.chooseAudio(firstAudio); model.chooseSubtitle(firstSubtitle)
            model.nudge(0.4)
            model.volume = 40
            NSApp.postEvent(testKey(code: 0, characters: "a"), atStart: false)
            NSApp.postEvent(testKey(code: 1, characters: "s"), atStart: false)
            let originalVideo = findVideo(in: window.contentView)
            DispatchQueue.main.asyncAfter(deadline: .now() + 1.1) { [self] in
                checks["audioShortcutSelectsNextTrack"] = model.selectedAudioID == secondAudio && model.mpv.number("aid") == Double(secondAudio)
                checks["subtitleShortcutSelectsNextTrack"] = model.selectedSubtitleID == secondSubtitle && model.mpv.number("sid") == Double(secondSubtitle)
                checks["subtitleTrackIndicator"] = model.indicator?.text.hasPrefix("Subtitles 2/2") == true
                checks["subtitleTimingIsPerTrack"] = abs(model.sync.offset) < 0.001
                model.volume = 45
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.7) { [self] in
                    checks["latestIndicatorOutlivesPreviousTimer"] = model.indicator?.text == "Volume 45%"
                    NSApp.postEvent(testKey(code: 0, characters: "a"), atStart: false)
                    NSApp.postEvent(testKey(code: 1, characters: "s"), atStart: false)
                    let commandF = testKey(code: 3, characters: "f", modifiers: .command)
                    // Let the queued track keys reach the window before fullscreen changes its responder.
                    DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) {
                        checks["commandFHandled"] = NSApp.mainMenu?.performKeyEquivalent(with: commandF) == true
                    }
                    DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [self] in
                        checks["enteredFullscreen"] = model.isFullscreen && window.styleMask.contains(.fullScreen)
                        checks["indicatorDismissedWhilePaused"] = model.paused && model.indicator == nil
                        checks["audioCycleWraps"] = model.selectedAudioID == firstAudio && model.mpv.number("aid") == Double(firstAudio)
                        checks["subtitleCycleIncludesOff"] = model.selectedSubtitleID == 0 && model.mpv.number("sid") == nil
                        let video = findVideo(in: window.contentView)
                        checks["videoSurfacePreserved"] = originalVideo != nil && originalVideo === video && model.mpv.rendererReady
                        if let video, let content = window.contentView {
                            // This test opened the subtitle panel, which stays beside the video in
                            // fullscreen. The video must fill the full height and the rest of the width.
                            let frame = video.convert(video.bounds, to: content)
                            let panelWidth: CGFloat = model.showSubtitles ? 321 : 0
                            checks["videoFillsFullscreen"] = abs(frame.minX) < 2 && abs(frame.minY) < 2
                                && abs(frame.height - content.bounds.height) < 2
                                && abs(content.bounds.width - panelWidth - frame.maxX) < 2
                        } else { checks["videoFillsFullscreen"] = false }
                        model.volume = 50
                        checks["indicatorAvailableInFullscreen"] = model.indicator?.text == "Volume 50%"
                        NSApp.postEvent(testKey(code: 1, characters: "s"), atStart: false)
                        DispatchQueue.main.asyncAfter(deadline: .now() + 0.2) { [self] in
                            checks["subtitleCycleWrapsInFullscreen"] = model.selectedSubtitleID == firstSubtitle && model.mpv.number("sid") == Double(firstSubtitle)
                            checks["subtitleCycleRestoresSavedTiming"] = abs(model.sync.offset - 0.4) < 0.001 && abs((model.mpv.number("sub-delay") ?? -99) - 0.4) < 0.001
                            if let path = ProcessInfo.processInfo.environment["PLAYER_INTERACTION_SCREENSHOT"],
                               let view = window.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                                view.cacheDisplay(in: view.bounds, to: bitmap)
                                try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
                            }
                            NSApp.postEvent(testKey(code: 53, characters: "\u{1b}"), atStart: false)
                            DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [self] in
                                checks["escapeExitedFullscreen"] = !model.isFullscreen && !window.styleMask.contains(.fullScreen)
                                checks["subtitlePanelPreferenceRestored"] = model.showSubtitles
                                checks["playbackStillLoaded"] = model.mpv.rendererReady && model.duration > 0
                                let result: [String: Any] = ["interactionChecks": checks]
                                let output = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"] ?? "/tmp/player-interactions.json"
                                if let data = try? JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys]) {
                                    try? data.write(to: URL(fileURLWithPath: output))
                                }
                                NSApp.postEvent(testKey(code: 13, characters: "w", modifiers: .command), atStart: false)
                            }
                        }
                    }
                }
            }
        }
    }

    private func testKey(code: UInt16, characters: String, modifiers: NSEvent.ModifierFlags = [], isRepeat: Bool = false) -> NSEvent {
        NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: modifiers,
                         timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
                         context: nil, characters: characters, charactersIgnoringModifiers: characters,
                         isARepeat: isRepeat, keyCode: code)!
    }

    private func findVideo(in view: NSView?) -> VideoView? {
        if let video = view as? VideoView { return video }
        for child in view?.subviews ?? [] { if let video = findVideo(in: child) { return video } }
        return nil
    }

    private func runSmokeTest() {
        // Runs only on explicitly supplied synthetic fixtures, never on user media automatically.
        model.volume = 0; model.showSubtitles = true; model.mpv.validateFrames = true
        DispatchQueue.main.asyncAfter(deadline: .now() + 4) { [self] in
            let playing = model.position > 0 && model.duration > 0
            let video = (model.mpv.number("video-params/w") ?? 0) > 0
            model.togglePause(); model.seek(8)
            if let track = model.subtitleTracks.first { model.chooseSubtitle(track.id) }
            DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [self] in
                model.nudge(0.5)
                let delay = model.mpv.number("sub-delay") ?? -99
                let seek = abs((model.mpv.number("time-pos") ?? -99) - 8) < 0.5
                var result: [String: Any] = ["playing": playing, "videoDecoded": video, "videoRendered": model.mpv.renderedVideo, "seek": seek,
                    "paused": model.mpv.flag("pause"), "subtitleTracks": model.subtitleTracks.count,
                    "subtitleCues": model.cues.count, "subtitleDelay": delay,
                    "rendererReady": model.mpv.rendererReady,
                    "windowNumber": window.windowNumber, "notice": model.notice ?? ""]
                if let fixture = model.media { model.open(fixture) }
                DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [self] in
                    result["savedDelayRestored"] = abs((model.mpv.number("sub-delay") ?? -99) - 0.5) < 0.001
                    result["resumeRestored"] = model.position >= 7.9 && model.position < 12
                    if !model.paused { model.togglePause() }
                    model.selectedCueID = model.cues.dropFirst().first?.id
                    if let data = try? JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys]) {
                        let output = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"] ?? "/tmp/player-smoke.json"
                        try? data.write(to: URL(fileURLWithPath: output))
                    }
                    if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_SCREENSHOT"],
                       let view = window.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                        view.cacheDisplay(in: view.bounds, to: bitmap)
                        try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
                    }
                    if !CommandLine.arguments.contains("--stay-open") { NSApp.terminate(nil) }
                }
            }
        }
    }
}
