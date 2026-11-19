import AppKit
import SwiftUI
import PlayerCore

@MainActor
func runIntroSmokeTest(model: PlayerModel, window: NSWindow) {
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
        var checks = ["chapterIntroLoaded": model.playbackIntro == IntroInterval(start: 0, end: 8)]
        checks["chapterOutroPreservesFollowingScene"] = model.playbackOutro == IntroInterval(start: 16, end: 20)
        model.seek(2); await settle()
        checks["buttonAvailableInsideIntro"] = model.canSkipIntro
        let playback = NSApp.mainMenu?.items.first(where: { $0.title == "Playback" })?.submenu
        let skipIndex = playback?.items.firstIndex(where: { $0.title == "Skip Intro" })
        checks["keyboardShortcutRegistered"] = skipIndex.map { playback?.items[$0].keyEquivalent == "i" } ?? false
        if let skipIndex { playback?.performActionForItem(at: skipIndex) }
        await settle()
        checks["skipSeeksToEndAndPreservesPause"] = abs(model.position - 8) < 0.4 && model.paused && !model.canSkipIntro
        model.seek(17); await settle()
        checks["outroButtonOnlyInsideRange"] = model.canSkipOutro && !model.canSkipIntro && model.skippableSegment == .outro
        let outroIndex = playback?.items.firstIndex(where: { $0.title == "Skip Outro" })
        checks["outroKeyboardShortcutRegistered"] = outroIndex.map { playback?.items[$0].keyEquivalent == "o" } ?? false
        if let outroIndex { playback?.performActionForItem(at: outroIndex) }
        await settle()
        checks["outroSkipPreservesFollowingSceneAndPause"] = abs(model.position - 20) < 0.4 && model.paused && !model.canSkipOutro && model.position < model.duration
        checks["manualSetupRemoved"] = playback?.items.contains(where: { $0.title == "Episode Intro…" || ($0.keyEquivalent == "i" && $0.keyEquivalentModifierMask.contains(.command)) }) == false
        model.seek(4); await settle()
        if model.audioTracks.count > 1 { model.chooseAudio(model.audioTracks[1].id, showFeedback: false) }
        checks["chapterDetectionSurvivesTrackChange"] = model.playbackIntro == IntroInterval(start: 0, end: 8)
        model.isFullscreen = true; window.contentView?.layoutSubtreeIfNeeded()
        checks["fullscreenUsesSameIntro"] = model.canSkipIntro
        model.isFullscreen = false
        model.onTogglePictureInPicture?(); await settle()
        checks["pictureInPictureUsesSameIntro"] = model.isPictureInPicture && model.canSkipIntro
        model.skipIntro(); await settle()
        checks["pictureInPictureSkipSeeksToEnd"] = abs(model.position - 8) < 0.4 && !model.canSkipIntro
        model.seek(17); await settle()
        checks["pictureInPictureUsesSameOutro"] = model.isPictureInPicture && model.canSkipOutro
        model.skipOutro(); await settle()
        checks["pictureInPictureOutroPreservesFollowingScene"] = abs(model.position - 20) < 0.4 && !model.canSkipOutro
        model.onTogglePictureInPicture?(); await settle()
        let dismissalIndex = playback?.items.firstIndex(where: { $0.title == "Dismiss Intro" })
        if let dismissalIndex { playback?.performActionForItem(at: dismissalIndex) }
        checks["dismissalActionWorks"] = model.introDismissed && model.playbackIntro == nil
        checks["introDismissalKeepsOutro"] = model.playbackOutro == IntroInterval(start: 16, end: 20)
        model.detectIntro()
        checks["dismissalSurvivesRescan"] = model.playbackIntro == nil
        model.open(media)
        for _ in 0..<60 { if model.loaded { break }; await settle(0.1) }
        if !model.paused { model.togglePause() }
        checks["dismissalSurvivesReopen"] = model.playbackIntro == nil
        if let dismissalIndex { playback?.performActionForItem(at: dismissalIndex) }
        checks["resetRestoresChapterDetection"] = model.playbackIntro == IntroInterval(start: 0, end: 8) && !model.introDismissed
        let outroDismissalIndex = playback?.items.firstIndex(where: { $0.title == "Dismiss Outro" })
        if let outroDismissalIndex { playback?.performActionForItem(at: outroDismissalIndex) }
        model.detectOutro()
        checks["outroDismissalKeepsIntroAndSurvivesRescan"] = model.outroDismissed && model.playbackOutro == nil && model.playbackIntro != nil
        model.open(media)
        for _ in 0..<60 { if model.loaded { break }; await settle(0.1) }
        checks["outroDismissalSurvivesReopen"] = model.outroDismissed && model.playbackOutro == nil
        if let outroDismissalIndex { playback?.performActionForItem(at: outroDismissalIndex) }
        checks["outroRestoreWorks"] = !model.outroDismissed && model.playbackOutro == IntroInterval(start: 16, end: 20)
        model.showHistory()
        checks["historyClearsIntroState"] = model.playbackIntro == nil && model.playbackOutro == nil && !model.canSkipIntro && !model.canSkipOutro && !model.analyzingIntro
        checks["allWindowsStayHidden"] = !NSApp.windows.contains(where: { $0.isVisible })
        finish(checks)
    }
}
