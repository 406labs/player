import AppKit
import SwiftUI
import PlayerCore

@main
enum PlayerApp {
    static func main() {
        let app = NSApplication.shared
        let delegate = AppDelegate()
        app.delegate = delegate
        app.setActivationPolicy(CommandLine.arguments.contains("--smoke-test") && CommandLine.arguments.contains("--headless") ? .prohibited : .regular)
        withExtendedLifetime(delegate) { app.run() }
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate {
    private var model: PlayerModel!
    private var window: NSWindow!
    private var preferencesWindow: NSWindow?
    private var keyMonitor: Any?
    private var hiddenRenderTimer: Timer?
    private var pendingFiles: [URL] = []
    private var terminating = false
    private var fullscreenTransition = false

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
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1120, height: 740),
            styleMask: [.titled, .closable, .miniaturizable, .resizable], backing: .buffered, defer: false)
        window.title = "Player"
        window.titleVisibility = .hidden
        window.titlebarAppearsTransparent = true
        window.backgroundColor = NSColor(PlayerPreferences.shared.surface)
        window.appearance = PlayerPreferences.shared.nativeAppearance
        window.minSize = NSSize(width: 800, height: 540)
        window.contentView = NSHostingView(rootView: ContentView(model: model))
        window.delegate = self; window.isReleasedWhenClosed = false
        let hiddenTest = CommandLine.arguments.contains("--smoke-test") && CommandLine.arguments.contains("--headless")
        installMenu(); installKeys()
        if hiddenTest {
            window.contentView?.layoutSubtreeIfNeeded()
            // Occluded windows do not receive automatic OpenGL redraws. Drive
            // the real renderer so hidden tests still validate decoded pixels.
            let timer = Timer(timeInterval: 1.0 / 30, repeats: true) { [weak self] _ in
                guard let self else { return }
                self.window.contentView?.layoutSubtreeIfNeeded()
                if let video = self.findVideo(in: self.window.contentView) { video.draw(video.bounds) }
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
            if CommandLine.arguments.contains("--preferences-test") { runPreferencesSmokeTest() }
            else if CommandLine.arguments.contains("--seek-test") { runSeekSmokeTest() }
            else if CommandLine.arguments.contains("--transcript-test") { runTranscriptSmokeTest() }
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
    func windowWillEnterFullScreen(_ notification: Notification) {
        fullscreenTransition = true
        window.makeFirstResponder(nil)
        model.isFullscreen = true
    }
    func windowDidEnterFullScreen(_ notification: Notification) { fullscreenTransition = false }
    func windowWillExitFullScreen(_ notification: Notification) { fullscreenTransition = true }
    func windowDidExitFullScreen(_ notification: Notification) {
        fullscreenTransition = false; model.isFullscreen = false
    }
    func windowDidFailToEnterFullScreen(_ window: NSWindow) {
        fullscreenTransition = false; model.isFullscreen = false
    }
    func windowDidFailToExitFullScreen(_ window: NSWindow) {
        fullscreenTransition = false; model.isFullscreen = true
    }
    func window(_ window: NSWindow, willUseFullScreenPresentationOptions proposedOptions: NSApplication.PresentationOptions) -> NSApplication.PresentationOptions {
        proposedOptions.subtracting([.hideMenuBar, .hideDock]).union([.autoHideToolbar, .autoHideMenuBar, .autoHideDock])
    }
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        guard model != nil else { return .terminateNow }
        if terminating { return .terminateLater }
        terminating = true
        hiddenRenderTimer?.invalidate()
        model.shutdown { sender.reply(toApplicationShouldTerminate: true) }
        return .terminateLater
    }

    private func installMenu() {
        let menu = NSMenu()
        let appMenu = NSMenu(); let appItem = NSMenuItem(); appItem.submenu = appMenu; menu.addItem(appItem)
        appMenu.addItem(withTitle: "About Player", action: #selector(about), keyEquivalent: "").target = self
        appMenu.addItem(.separator())
        appMenu.addItem(withTitle: "Settings…", action: #selector(showPreferences), keyEquivalent: ",").target = self
        appMenu.addItem(.separator())
        appMenu.addItem(withTitle: "Hide Player", action: #selector(NSApplication.hide(_:)), keyEquivalent: "h")
        appMenu.addItem(withTitle: "Quit Player", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        let file = NSMenu(title: "File"); let fileItem = NSMenuItem(title: "File", action: nil, keyEquivalent: "")
        fileItem.submenu = file; menu.addItem(fileItem)
        file.addItem(withTitle: "Open…", action: #selector(openFile), keyEquivalent: "o").target = self
        let subtitle = file.addItem(withTitle: "Open Subtitles…", action: #selector(openSubtitles), keyEquivalent: "O"); subtitle.target = self
        file.addItem(withTitle: "Show in Finder", action: #selector(revealFile), keyEquivalent: "r").target = self
        file.addItem(.separator())
        file.addItem(withTitle: "Close Window", action: #selector(NSWindow.performClose(_:)), keyEquivalent: "w")
        let edit = NSMenu(title: "Edit"); let editItem = NSMenuItem(title: "Edit", action: nil, keyEquivalent: "")
        editItem.submenu = edit; menu.addItem(editItem)
        edit.addItem(withTitle: "Cut", action: #selector(NSText.cut(_:)), keyEquivalent: "x")
        edit.addItem(withTitle: "Copy", action: #selector(NSText.copy(_:)), keyEquivalent: "c")
        edit.addItem(withTitle: "Paste", action: #selector(NSText.paste(_:)), keyEquivalent: "v")
        edit.addItem(withTitle: "Select All", action: #selector(NSText.selectAll(_:)), keyEquivalent: "a")
        let view = NSMenu(title: "View"); let viewItem = NSMenuItem(title: "View", action: nil, keyEquivalent: "")
        viewItem.submenu = view; menu.addItem(viewItem)
        view.addItem(withTitle: "Playback History", action: #selector(showHistory), keyEquivalent: "").target = self
        view.addItem(withTitle: "Subtitle Timing", action: #selector(toggleSubtitles), keyEquivalent: "s").target = self
        let full = view.addItem(withTitle: "Toggle Full Screen", action: #selector(fullscreen), keyEquivalent: "f")
        full.target = self; full.keyEquivalentModifierMask = [.command]
        NSApp.mainMenu = menu
    }
    private func installKeys() {
        keyMonitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { [weak self] event in
            guard let self, event.window === self.window, self.window.attachedSheet == nil else { return event }
            if event.keyCode == 53 && (self.model.isFullscreen || self.window.styleMask.contains(.fullScreen)) {
                if !self.fullscreenTransition { self.fullscreen() }
                return nil
            }
            if event.keyCode == 3 && event.modifierFlags.intersection([.command, .control, .option, .shift]) == [.command, .control] {
                self.fullscreen(); return nil
            }
            guard !(self.window.firstResponder is NSTextView),
                  event.modifierFlags.intersection([.command, .control, .option]).isEmpty else { return event }
            switch event.keyCode {
            case 0: self.model.cycleAudio()
            case 1: self.model.cycleSubtitle()
            case 45: self.model.navigateFolder(1)
            case 35: self.model.navigateFolder(-1)
            case 49: self.model.togglePause()
            case 123: self.model.skip(-10)
            case 124: self.model.skip(10)
            case 126: self.model.volume = min(100, self.model.volume + 5)
            case 125: self.model.volume = max(0, self.model.volume - 5)
            case 33:
                if event.modifierFlags.contains(.shift) { self.model.nudgeAudio(-0.1) }
                else { self.model.nudge(-0.1) }
            case 30:
                if event.modifierFlags.contains(.shift) { self.model.nudgeAudio(0.1) }
                else { self.model.nudge(0.1) }
            case 46: self.model.volume = self.model.volume == 0 ? 80 : 0
            case 3: self.fullscreen()
            default: return event
            }
            return nil
        }
    }
    @objc private func showPreferences() {
        if preferencesWindow == nil {
            let panel = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 500, height: 420),
                                 styleMask: [.titled, .closable], backing: .buffered, defer: false)
            panel.title = "Settings"
            panel.isReleasedWhenClosed = false
            panel.contentView = NSHostingView(rootView: PreferencesView())
            panel.collectionBehavior = [.fullScreenAuxiliary]
            panel.center()
            preferencesWindow = panel
        }
        preferencesWindow?.appearance = PlayerPreferences.shared.nativeAppearance
        preferencesWindow?.makeKeyAndOrderFront(nil)
    }

    @objc private func openFile() { model.openPanel() }
    @objc private func openSubtitles() { model.openPanel(subtitles: true) }
    @objc private func toggleSubtitles() { model.showSubtitles.toggle() }
    @objc private func showHistory() { model.showHistory() }
    @objc private func fullscreen() {
        guard !fullscreenTransition else { return }
        window.toggleFullScreen(nil)
    }
    @objc private func revealFile() { if let url = model.media { NSWorkspace.shared.activateFileViewerSelecting([url]) } }
    @objc private func about() {
        NSApp.orderFrontStandardAboutPanel(options: [.applicationName: "Player", .applicationVersion: "0.1.0",
            .credits: NSAttributedString(string: "Local media. Saved subtitle timing. Your place in Finder.\nPlayback powered by mpv.")])
    }

    private func runPreferencesSmokeTest() {
        Task { @MainActor in
            let name = "com.carlos.player.preferences-test.\(UUID().uuidString)"
            let store = UserDefaults(suiteName: name)!
            defer { store.removePersistentDomain(forName: name) }
            let settings = PlayerPreferences(defaults: store)
            var checks = ["selectedDefaults": settings.controllerHeight == 48 && settings.skin == "Mineral"
                && settings.appearance == "Dark" && settings.previousNext]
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
            checks["customBackgroundKeepsReadableText"] = restored.colorScheme == .light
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
            checks["settingsWindowOpened"] = preferencesWindow?.isVisible == true
            if let view = preferencesWindow?.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                view.cacheDisplay(in: view.bounds, to: bitmap)
                try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: "/tmp/player-preferences.png"))
            }
            preferencesWindow?.performClose(nil)
            checks["closingSettingsKeepsPlayerOpen"] = preferencesWindow?.isVisible == false && window.isVisible
            showPreferences()
            checks["settingsCanReopen"] = preferencesWindow?.isVisible == true
            preferencesWindow?.close()
            window.appearance = PlayerPreferences.shared.nativeAppearance
            let data = try? JSONSerialization.data(withJSONObject: checks, options: [.prettyPrinted, .sortedKeys])
            try? data?.write(to: URL(fileURLWithPath: "/tmp/player-preferences-checks.json"))
            NSApp.terminate(nil)
        }
    }

    private func runSeekSmokeTest() {
        model.volume = 0; model.engine.validateFrames = true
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
            checks["decoderLandsOnLatestTarget"] = abs((model.engine.number("time-pos") ?? -99) - 6) < 0.3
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
            checks["timelineDragReachesTarget"] = abs((model.engine.number("time-pos") ?? -99) - 3) < 0.3
            model.setScrubbing(true)
            let framesBeforeScrub = model.engine.renderedFrames
            model.scrub(to: 7)
            await settle(0.25)
            checks["pausedScrubUpdatesVideoBeforeRelease"] = model.isSeeking && model.paused
                && abs((model.engine.number("time-pos") ?? -99) - 7) < 0.3 && model.engine.renderedFrames > framesBeforeScrub
            model.scrub(to: 11); model.scrub(to: 15); model.scrub(to: 9)
            // A native slider runs the event-tracking run loop until the mouse is released.
            let framesBeforeTracking = model.engine.renderedFrames
            trackMouse(for: 0.35)
            checks["scrubCoalescesToLatestPositionWhileTracking"] = model.isSeeking && abs(model.position - 9) < 0.01
                && abs((model.engine.number("time-pos") ?? -99) - 9) < 0.3
            checks["videoRendersDuringMouseTracking"] = model.engine.renderedFrames > framesBeforeTracking
            model.scrub(to: 12); model.scrub(to: 14.25)
            model.setScrubbing(false)
            await settle(0.4)
            checks["scrubReleaseCommitsExactFinalPosition"] = !model.isSeeking && model.paused
                && abs((model.engine.number("time-pos") ?? -99) - 14.25) < 0.15
            model.togglePause()
            model.setScrubbing(true); model.scrub(to: 5)
            await settle(0.3)
            checks["playingScrubPausesButUpdatesPreview"] = model.paused && model.isSeeking
                && abs((model.engine.number("time-pos") ?? -99) - 5) < 0.15
            let heldPosition = model.engine.number("time-pos") ?? -99
            await settle(0.6)
            checks["holdingSliderKeepsVideoStill"] = model.engine.flag("pause")
                && abs((model.engine.number("time-pos") ?? -99) - heldPosition) < 0.05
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
                if let scroll = view as? NSScrollView { return scroll }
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
            await settle(0.2)
            model.showSubtitles = true
            await settle(0.7)
            checks["reopeningPanelFollowsCurrentCue"] = (scrollView(in: window.contentView)?.documentVisibleRect.minY ?? 0) > followedY + 1_000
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
                await captureLayouts("history")
                if let path = ProcessInfo.processInfo.environment["PLAYER_HISTORY_SCREENSHOT"],
                   let view = window.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                    view.cacheDisplay(in: view.bounds, to: bitmap)
                    try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
                }
                if let previous = model.history.last {
                    model.openHistory(previous)
                    await settle(1.5)
                    checks["historyClickResumes"] = model.media == previous.url && model.engine.path == previous.url.path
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
                    model.clearHistory()
                    checks["clearHistoryKeepsMediaAndProgress"] = model.history.isEmpty
                        && FileManager.default.fileExists(atPath: previous.url.path)
                        && RecordStore().load(for: previous.url).position >= 5.9
                    await captureLayouts("empty")
                } else { checks["historyClickResumes"] = false }
            } else {
                await settle(4)
                let original = model.media!
                checks["onlyPlayedFilesAreRecorded"] = model.history.count == 1 && model.history.first?.url == original
                model.togglePause(); model.seek(6); model.nudge(0.4); model.nudgeAudio(0.2)
                await settle(0.3)
                model.showHistory()
                await settle(0.3)
                checks["homeStopsPlayback"] = model.media == nil && model.paused && model.engine.flag("idle-active")
                checks["homeShowsSavedProgress"] = abs((model.history.first?.position ?? -99) - 6) < 0.25
                let next = original.deletingLastPathComponent().appendingPathComponent("Another episode.mkv")
                model.open(next)
                await settle()
                model.togglePause(); model.seek(10)
                await settle(0.3)
                model.showHistory()
                checks["historyOrdersMostRecentFirst"] = model.history.map(\.url) == [next, original]
                checks["secondFileProgressSaved"] = abs((model.history.first?.position ?? -99) - 10) < 0.25
            }
            if let data = try? JSONSerialization.data(withJSONObject: ["historyChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: output))
            }
            NSApp.terminate(nil)
        }
    }

    @MainActor private func captureLayouts(_ name: String) async {
        guard let directory = ProcessInfo.processInfo.environment["PLAYER_UI_SCREENSHOT_DIR"] else { return }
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
                && abs((model.engine.number("audio-delay") ?? -99) + 0.1) < 0.001
                && abs(model.sync.offset - 0.1) < 0.001
            NSApp.postEvent(testKey(code: 30, characters: "}", modifiers: .shift), atStart: false)
            NSApp.postEvent(testKey(code: 30, characters: "}", modifiers: .shift), atStart: false)
            await settle()
            checks["shiftRightMakesAudioLater"] = abs(model.audioDelay - 0.1) < 0.001
                && abs((model.engine.number("audio-delay") ?? -99) - 0.1) < 0.001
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
            checks["resetAudioTiming"] = model.audioDelay == 0 && model.engine.number("audio-delay") == 0
            model.chooseAudio(secondAudio)
            model.open(original)
            await settle(1.5)
            checks["reopenRestoresAudioSelectionAndTiming"] = model.selectedAudioID == secondAudio
                && abs(model.audioDelay + 0.2) < 0.001 && abs((model.engine.number("audio-delay") ?? -99) + 0.2) < 0.001
            checks["reopenStillResumesPlayback"] = model.position >= 5.9 && model.position < 9
            let saved = RecordStore().load(for: original)
            checks["audioTimingSavedWithFile"] = saved.audioDelayByTrack.values.contains(-0.2)
            let output = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"] ?? "/tmp/player-sync.json"
            if let data = try? JSONSerialization.data(withJSONObject: ["syncChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: output))
            }
            NSApp.postEvent(testKey(code: 13, characters: "w", modifiers: .command), atStart: false)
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
                && model.engine.path == model.media?.path && model.duration > 0
            checks["switchKeepsFullscreen"] = model.isFullscreen && window.styleMask.contains(.fullScreen)
            checks["nextFileIndicator"] = model.indicator?.text.contains("Episode 10.mkv") == true
            checks["outgoingProgressSaved"] = abs(RecordStore().load(for: original).position - 6) < 0.25
            checks["subtitleTimingDoesNotLeak"] = abs(model.sync.offset) < 0.001
            checks["audioTimingDoesNotLeak"] = abs(model.audioDelay) < 0.001 && model.engine.number("audio-delay") == 0
            NSApp.postEvent(testKey(code: 45, characters: "n"), atStart: false)
            await settle(0.2)
            checks["lastFileDoesNotWrap"] = model.media?.lastPathComponent == "Episode 10.mkv"
                && model.indicator?.text == "Last file in this folder"
            NSApp.postEvent(testKey(code: 35, characters: "p"), atStart: false)
            await settle()
            checks["previousKeyRestoresFile"] = model.media == original && model.engine.path == original.path
            checks["previousFileResumes"] = model.position >= 5.9 && model.position < 9
            checks["previousFileRestoresSubtitleTiming"] = abs(model.sync.offset - 0.4) < 0.001
            checks["previousFileRestoresAudioTiming"] = abs(model.audioDelay - 0.2) < 0.001
                && abs((model.engine.number("audio-delay") ?? -99) - 0.2) < 0.001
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
                && model.engine.path == model.media?.path && model.duration > 0
            let output = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"] ?? "/tmp/player-folder.json"
            if let data = try? JSONSerialization.data(withJSONObject: ["folderChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: output))
            }
            NSApp.postEvent(testKey(code: 13, characters: "w", modifiers: .command), atStart: false)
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
                checks["audioShortcutSelectsNextTrack"] = model.selectedAudioID == secondAudio && model.engine.number("aid") == Double(secondAudio)
                checks["subtitleShortcutSelectsNextTrack"] = model.selectedSubtitleID == secondSubtitle && model.engine.number("sid") == Double(secondSubtitle)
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
                        checks["audioCycleWraps"] = model.selectedAudioID == firstAudio && model.engine.number("aid") == Double(firstAudio)
                        checks["subtitleCycleIncludesOff"] = model.selectedSubtitleID == 0 && model.engine.number("sid") == nil
                        let video = findVideo(in: window.contentView)
                        checks["videoSurfacePreserved"] = originalVideo != nil && originalVideo === video && model.engine.rendererReady
                        if let video, let content = window.contentView {
                            checks["videoFillsFullscreen"] = abs(video.bounds.width - content.bounds.width) < 2
                                && abs(video.bounds.height - content.bounds.height) < 2
                        } else { checks["videoFillsFullscreen"] = false }
                        model.volume = 50
                        checks["indicatorAvailableInFullscreen"] = model.indicator?.text == "Volume 50%"
                        NSApp.postEvent(testKey(code: 1, characters: "s"), atStart: false)
                        DispatchQueue.main.asyncAfter(deadline: .now() + 0.2) { [self] in
                            checks["subtitleCycleWrapsInFullscreen"] = model.selectedSubtitleID == firstSubtitle && model.engine.number("sid") == Double(firstSubtitle)
                            checks["subtitleCycleRestoresSavedTiming"] = abs(model.sync.offset - 0.4) < 0.001 && abs((model.engine.number("sub-delay") ?? -99) - 0.4) < 0.001
                            if let path = ProcessInfo.processInfo.environment["PLAYER_INTERACTION_SCREENSHOT"],
                               let view = window.contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                                view.cacheDisplay(in: view.bounds, to: bitmap)
                                try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
                            }
                            NSApp.postEvent(testKey(code: 53, characters: "\u{1b}"), atStart: false)
                            DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [self] in
                                checks["escapeExitedFullscreen"] = !model.isFullscreen && !window.styleMask.contains(.fullScreen)
                                checks["subtitlePanelPreferenceRestored"] = model.showSubtitles
                                checks["playbackStillLoaded"] = model.engine.rendererReady && model.duration > 0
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
        model.volume = 0; model.showSubtitles = true; model.engine.validateFrames = true
        DispatchQueue.main.asyncAfter(deadline: .now() + 4) { [self] in
            let playing = model.position > 0 && model.duration > 0
            let video = (model.engine.number("video-params/w") ?? 0) > 0
            model.togglePause(); model.seek(8)
            if let track = model.subtitleTracks.first { model.chooseSubtitle(track.id) }
            DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [self] in
                model.nudge(0.5)
                let delay = model.engine.number("sub-delay") ?? -99
                let seek = abs((model.engine.number("time-pos") ?? -99) - 8) < 0.5
                var result: [String: Any] = ["playing": playing, "videoDecoded": video, "videoRendered": model.engine.renderedVideo, "seek": seek,
                    "paused": model.engine.flag("pause"), "subtitleTracks": model.subtitleTracks.count,
                    "subtitleCues": model.cues.count, "subtitleDelay": delay,
                    "rendererReady": model.engine.rendererReady,
                    "windowNumber": window.windowNumber, "notice": model.notice ?? ""]
                if let fixture = model.media { model.open(fixture) }
                DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [self] in
                    result["savedDelayRestored"] = abs((model.engine.number("sub-delay") ?? -99) - 0.5) < 0.001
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
