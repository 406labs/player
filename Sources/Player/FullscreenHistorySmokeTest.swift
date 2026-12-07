import AppKit
import PlayerCore
import PlayerPresentation

@MainActor
func runFullscreenHistorySmokeTest(model: PlayerModel, window: NSWindow) {
    model.volume = 0
    Task { @MainActor in
        func settle(_ seconds: Double = 0.3) async {
            try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
        }
        func waitForLoad() async {
            for _ in 0..<40 {
                if model.loaded && model.duration > 0 { return }
                await settle(0.1)
            }
        }
        func capturesHome(_ name: String) -> Bool {
            guard let view = window.contentView else { return false }
            view.layoutSubtreeIfNeeded()
            guard let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) else { return false }
            view.cacheDisplay(in: view.bounds, to: bitmap)
            try? bitmap.representation(using: .png, properties: [:])?.write(
                to: URL(fileURLWithPath: "/tmp/player-fullscreen-history-\(name).png"))
            // The light history/empty canvas should fill the viewport. The
            // regression rendered the black video surface instead.
            var lightSamples = 0
            for row in 1...5 {
                for column in 1...5 {
                    if let color = bitmap.colorAt(x: bitmap.pixelsWide * column / 6,
                                                   y: bitmap.pixelsHigh * row / 6)?.usingColorSpace(.deviceRGB),
                       min(color.redComponent, color.greenComponent, color.blueComponent) > 0.5 {
                        lightSamples += 1
                    }
                }
            }
            return lightSamples >= 20
        }
        let preferences = PlayerPreferences.shared
        preferences.appearance = "Light"; preferences.skin = "Paper"
        preferences.nextFileBehavior = .ask
        await waitForLoad()
        let original = model.media!
        var checks: [String: Bool] = [:]
        model.showHistory()
        await settle()
        checks["windowedHistoryRenders"] = !model.history.isEmpty && capturesHome("windowed")
        // Exercise the fullscreen layout without opening a desktop Space.
        model.isFullscreen = true
        await settle()
        checks["enteringFullscreenShowsHistory"] = capturesHome("entered")
            && window.firstResponder is NSTextView

        model.open(original)
        await waitForLoad()
        let shortcut = NSEvent.keyEvent(with: .keyDown, location: .zero,
            modifierFlags: [.command, .shift], timestamp: ProcessInfo.processInfo.systemUptime,
            windowNumber: window.windowNumber, context: nil, characters: "H",
            charactersIgnoringModifiers: "H", isARepeat: false, keyCode: 4)!
        checks["fullscreenHistoryShortcutHandled"] = NSApp.mainMenu?.performKeyEquivalent(with: shortcut) == true
        await settle()
        checks["shortcutShowsHistoryWithoutLeavingFullscreen"] = model.media == nil && model.isFullscreen
            && capturesHome("shortcut") && window.firstResponder is NSTextView

        model.open(original)
        await waitForLoad()
        if !model.paused { model.togglePause() }
        model.seek(model.duration - 0.3, showFeedback: false)
        await settle()
        if model.paused { model.togglePause() }
        for _ in 0..<40 {
            if model.nextFilePrompt != nil { break }
            await settle(0.1)
        }
        checks["fullscreenEOFOffersHistory"] = model.nextFilePrompt != nil && model.isFullscreen
        if let prompt = model.nextFilePrompt { model.respondToNextFile(prompt, loadNext: false, remember: false) }
        await settle()
        checks["completionShowsHistoryWithoutLeavingFullscreen"] = model.media == nil && model.isFullscreen
            && model.nextFilePrompt == nil && capturesHome("completion") && window.firstResponder is NSTextView

        if let group = PlaybackHistoryFolder.groups(in: model.history, query: "").first {
            let next = original.deletingLastPathComponent().appendingPathComponent("Episode 2.mkv")
            checks["nextEpisodeIsOutsideHistory"] = group.lastPlayed.isFinished && !model.history.contains { $0.url == next }
            checks["cardKeepsLastSeenChapterAfterEOF"] = group.lastPlayed.chapterTitle == "Ending"
            let probe = HistoryCardSmokeProbe(window: window)
            let playNext = "Play Next File.\(group.lastPlayed.id)"
            checks["completedCardOffersPlayNextFile"] = probe.find(playNext) != nil
            probe.click(playNext)
            await waitForLoad()
            await settle()
            checks["finishedFolderEntryPlaysNextInFullscreen"] = model.loaded && model.media == next
                && model.isFullscreen && !model.paused && model.position > 0
        } else { checks["finishedFolderEntryPlaysNextInFullscreen"] = false }
        var time: TimeInterval = 0
        var hides = 0, shows = 0
        let controller = FullscreenControls(model: model, window: window, automatic: false,
            now: { time }, isActive: { true }, hideCursor: { hides += 1 }, showCursor: { shows += 1 })
        controller.update(); time = 4; controller.update()
        checks["fullscreenPlaybackHidesCursor"] = controller.cursorHidden
        model.showHistory(); controller.update()
        await settle()
        checks["historyRestoresCursorAndHidesPlaybackControls"] = !controller.cursorHidden && hides == shows
            && !model.fullscreenControlsVisible && !controller.hasPendingHide && model.isFullscreen
        controller.stop()
        model.clearHistory()
        await settle()
        checks["emptyHistoryRendersInFullscreen"] = model.history.isEmpty && capturesHome("empty")
        model.isFullscreen = false
        await settle()
        checks["leavingFullscreenKeepsHomeVisible"] = capturesHome("exited")
        checks["headlessKeepsWindowsHidden"] = !NSApp.windows.contains(where: { $0.isVisible })
        if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
           let data = try? JSONSerialization.data(withJSONObject: ["fullscreenHistoryChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
            try? data.write(to: URL(fileURLWithPath: path))
        }
        NSApp.terminate(nil)
    }
}
