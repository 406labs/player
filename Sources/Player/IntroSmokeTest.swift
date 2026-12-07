import AppKit
import SwiftUI
import PlayerCore
import PlayerPresentation

@MainActor
func runIntroSmokeTest(model: PlayerModel, window: NSWindow) {
    // Sub-millisecond ends exercise paused seek timestamp rounding; the outro
    // leaves a following scene so skipping must stop at its end, not at EOF.
    model.smokeTestSegments = [.intro: IntroInterval(start: 0, end: 8.042236),
                               .outro: IntroInterval(start: 16, end: 20.042236)]
    Task { @MainActor in
        func settle(_ seconds: Double = 0.2) async {
            try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
            window.contentView?.layoutSubtreeIfNeeded()
        }
        func finish(_ checks: [String: Bool]) {
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: ["introChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
        model.volume = 0
        for _ in 0..<60 { if model.loaded { break }; await settle(0.1) }
        guard let media = model.media, model.loaded else { finish(["loaded": false]); return }
        if !model.paused { model.togglePause() }
        var checks = ["introLoaded": model.playbackIntro == IntroInterval(start: 0, end: 8.042236)]
        checks["outroPreservesFollowingScene"] = model.playbackOutro == IntroInterval(start: 16, end: 20.042236)
        model.seek(2); await settle()
        checks["buttonAvailableInsideIntro"] = model.canSkipIntro
        let playback = NSApp.mainMenu?.items.first(where: { $0.title == "Playback" })?.submenu
        let skipIndex = playback?.items.firstIndex(where: { $0.title == "Skip Intro or Outro" })
        checks["keyboardShortcutRegistered"] = skipIndex.map { playback?.items[$0].keyEquivalent == "i" } ?? false
        if let skipIndex { playback?.performActionForItem(at: skipIndex) }
        await settle(1)
        print("Paused intro skip: target=\(model.playbackIntro?.end ?? -1), position=\(model.position)")
        checks["skipSeeksToEndAndPreservesPause"] = abs(model.position - 8) < 0.4 && model.paused && !model.canSkipIntro
        let introLanding = model.position
        model.skipSegment(.intro)
        checks["repeatedIntroSkipDoesNothingAtEndpoint"] = model.position == introLanding
        model.seek(17); await settle()
        checks["outroButtonOnlyInsideRange"] = model.canSkipOutro && !model.canSkipIntro && model.skippableSegment == .outro
        checks["oneSharedSegmentShortcut"] = playback?.items.filter { $0.keyEquivalent == "i" }.count == 1
            && playback?.items.contains(where: { $0.keyEquivalent == "o" }) == false
        if let skipIndex { playback?.performActionForItem(at: skipIndex) }
        await settle(1)
        print("Paused outro skip: target=\(model.playbackOutro?.end ?? -1), position=\(model.position)")
        checks["outroSkipPreservesFollowingSceneAndPause"] = abs(model.position - 20) < 0.4 && model.paused && !model.canSkipOutro && model.position < model.duration
        let outroLanding = model.position
        model.skipSegment(.outro)
        checks["repeatedOutroSkipDoesNothingAtEndpoint"] = model.position == outroLanding
        func pressKey(_ characters: String, code: UInt16) {
            let event = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: [],
                timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
                context: nil, characters: characters, charactersIgnoringModifiers: characters,
                isARepeat: false, keyCode: code)!
            NSApp.sendEvent(event)
        }
        model.seek(2); await settle()
        checks["seekingBackRestoresIntroSkip"] = model.canSkipIntro
        pressKey("i", code: 34); await settle()
        checks["sharedKeySkipsIntro"] = abs(model.position - 8) < 0.4 && model.paused
        model.seek(17); await settle()
        checks["seekingBackRestoresOutroSkip"] = model.canSkipOutro
        pressKey("o", code: 31); await settle()
        checks["oldOutroKeyDoesNotSkip"] = abs(model.position - 17) < 0.4 && model.paused
        pressKey("i", code: 34); await settle()
        checks["sharedKeySkipsOutro"] = abs(model.position - 20) < 0.4 && model.paused
        model.seek(12); await settle()
        pressKey("i", code: 34); await settle()
        checks["sharedKeyDoesNothingOutsideSegments"] = abs(model.position - 12) < 0.4 && model.paused
        checks["manualSetupRemoved"] = playback?.items.contains(where: { $0.title == "Episode Intro…" || ($0.keyEquivalent == "i" && $0.keyEquivalentModifierMask.contains(.command)) }) == false
        model.seek(4); await settle()
        if model.audioTracks.count > 1 { model.chooseAudio(model.audioTracks[1].id, showFeedback: false) }
        checks["detectionSurvivesTrackChange"] = model.playbackIntro == IntroInterval(start: 0, end: 8.042236)
        model.isFullscreen = true; window.contentView?.layoutSubtreeIfNeeded()
        checks["fullscreenUsesSameIntro"] = model.canSkipIntro
        model.isFullscreen = false
        model.onTogglePictureInPicture?(); await settle()
        checks["pictureInPictureUsesSameIntro"] = model.isPictureInPicture && model.canSkipIntro
        model.skipCurrentSegment(); await settle()
        checks["pictureInPictureSkipSeeksToEnd"] = abs(model.position - 8) < 0.4 && !model.canSkipIntro
        model.seek(17); await settle()
        checks["pictureInPictureUsesSameOutro"] = model.isPictureInPicture && model.canSkipOutro
        model.skipCurrentSegment(); await settle()
        checks["pictureInPictureOutroPreservesFollowingScene"] = abs(model.position - 20) < 0.4 && !model.canSkipOutro
        model.onTogglePictureInPicture?(); await settle()
        let dismissalIndex = playback?.items.firstIndex(where: { $0.title == "Dismiss Intro" })
        if let dismissalIndex { playback?.performActionForItem(at: dismissalIndex) }
        checks["dismissalActionWorks"] = model.introDismissed && model.playbackIntro == nil
        checks["introDismissalKeepsOutro"] = model.playbackOutro == IntroInterval(start: 16, end: 20.042236)
        model.detectIntro()
        checks["dismissalSurvivesRescan"] = model.playbackIntro == nil
        model.open(media)
        for _ in 0..<60 { if model.loaded { break }; await settle(0.1) }
        if !model.paused { model.togglePause() }
        checks["dismissalSurvivesReopen"] = model.playbackIntro == nil
        if let dismissalIndex { playback?.performActionForItem(at: dismissalIndex) }
        checks["resetRestoresDetection"] = model.playbackIntro == IntroInterval(start: 0, end: 8.042236) && !model.introDismissed
        let outroDismissalIndex = playback?.items.firstIndex(where: { $0.title == "Dismiss Outro" })
        if let outroDismissalIndex { playback?.performActionForItem(at: outroDismissalIndex) }
        model.detectOutro()
        checks["outroDismissalKeepsIntroAndSurvivesRescan"] = model.outroDismissed && model.playbackOutro == nil && model.playbackIntro != nil
        model.open(media)
        for _ in 0..<60 { if model.loaded { break }; await settle(0.1) }
        checks["outroDismissalSurvivesReopen"] = model.outroDismissed && model.playbackOutro == nil
        if let outroDismissalIndex { playback?.performActionForItem(at: outroDismissalIndex) }
        checks["outroRestoreWorks"] = !model.outroDismissed && model.playbackOutro == IntroInterval(start: 16, end: 20.042236)
        let preferences = PlayerPreferences.shared
        checks["autoSkipDefaultsOff"] = !preferences.autoSkipIntros && !preferences.autoSkipOutros && preferences.fingerprintStorageMB == 100
        let suite = SmokeDefaults.suite("segment-preferences.\(UUID().uuidString)")
        let defaults = UserDefaults(suiteName: suite)!
        let saved = PlayerPreferences(defaults: defaults)
        saved.autoSkipIntros = true; saved.autoSkipOutros = false; saved.fingerprintStorageMB = 25
        let restored = PlayerPreferences(defaults: defaults)
        checks["segmentSettingsPersistIndependently"] = restored.autoSkipIntros && !restored.autoSkipOutros && restored.fingerprintStorageMB == 25
        restored.resetPlayback()
        let reset = PlayerPreferences(defaults: defaults)
        checks["segmentSettingsReset"] = !reset.autoSkipIntros && !reset.autoSkipOutros && reset.fingerprintStorageMB == 100
        defaults.removePersistentDomain(forName: suite)

        // A new media session resets the once-per-segment guard.
        model.open(media)
        for _ in 0..<60 { if model.loaded { break }; await settle(0.1) }
        if !model.paused { model.togglePause() }
        model.seek(2); await settle()
        preferences.autoSkipIntros = true
        await settle(0.4)
        checks["autoSkipDoesNotMovePausedPlayback"] = abs(model.position - 2) < 0.4 && model.paused
        model.togglePause(); await settle(0.8)
        checks["introAutomaticallySkipsDuringPlayback"] = model.position >= 8 && model.position < 10 && !model.paused
        model.togglePause(); model.seek(2); await settle()
        model.togglePause(); await settle(0.6)
        checks["seekBackCanWatchAutomaticallySkippedIntro"] = model.position > 2 && model.position < 4
        model.togglePause(); model.seek(17); await settle()
        model.togglePause(); await settle(0.6)
        checks["introOptionDoesNotEnableOutroSkipping"] = model.position > 17 && model.position < 19
        model.togglePause(); preferences.autoSkipOutros = true
        model.togglePause(); await settle(0.6)
        checks["outroAutomaticallySkipsAndPreservesFollowingScene"] = model.position >= 20 && model.position < 22 && !model.paused
        model.togglePause(); model.seek(17); await settle()
        model.togglePause(); await settle(0.6)
        checks["seekBackCanWatchAutomaticallySkippedOutro"] = model.position > 17 && model.position < 19
        model.togglePause()
        preferences.autoSkipIntros = false; preferences.autoSkipOutros = false
        model.open(media)
        for _ in 0..<60 { if model.loaded { break }; await settle(0.1) }
        if !model.paused { model.togglePause() }
        model.dismissIntro(); model.seek(2); await settle()
        preferences.autoSkipIntros = true
        model.togglePause(); await settle(0.6)
        checks["dismissedIntroNeverAutoSkips"] = model.position > 2 && model.position < 4 && model.introDismissed
        model.togglePause(); model.detectIntro(reset: true)
        model.togglePause(); await settle(0.6)
        checks["restoredDetectionCanAutoSkipInNewSession"] = model.position >= 8 && model.position < 10
        model.togglePause(); preferences.resetPlayback()

        let settings = SettingsWindow(contentRect: NSRect(origin: .zero, size: PreferencesView.windowSize),
            styleMask: [.titled, .closable], backing: .buffered, defer: false)
        settings.isReleasedWhenClosed = false
        settings.contentView = NSHostingView(rootView: PreferencesView(tab: "playback"))
        await settle()
        if let view = settings.contentView {
            view.layoutSubtreeIfNeeded()
            if let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                view.cacheDisplay(in: view.bounds, to: bitmap)
                if let data = bitmap.representation(using: .png, properties: [:]) {
                    try? data.write(to: URL(fileURLWithPath: "/tmp/player-episode-settings.png"))
                    checks["playbackSettingsRenderHeadlessly"] = true
                }
            }
        }
        settings.close()
        model.showHistory()
        checks["historyClearsIntroState"] = model.playbackIntro == nil && model.playbackOutro == nil && !model.canSkipIntro && !model.canSkipOutro && !model.analyzingIntro
        checks["allWindowsStayHidden"] = !NSApp.windows.contains(where: { $0.isVisible })
        finish(checks)
    }
}
