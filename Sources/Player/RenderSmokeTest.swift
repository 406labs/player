import AppKit
import MPVBridge
import PlayerEngine

/// Exercise the real layer display cycle: no synthetic draw timer.
@MainActor
func runRenderSmokeTest(model: PlayerModel, window: NSWindow) {
    model.engine.set("mute", "yes")
    model.engine.validateFrames = true
    Task { @MainActor in
        func settle(_ seconds: Double) async {
            try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
        }
        func video(in view: NSView?) -> VideoView? {
            guard let view else { return nil }
            if let video = view as? VideoView { return video }
            return view.subviews.lazy.compactMap { video(in: $0) }.first
        }
        var checks: [String: Bool] = [:]
        for _ in 0..<80 { if model.loaded { break }; await settle(0.1) }
        checks["mediaLoaded"] = model.loaded
        let preferences = PlayerPreferences.shared
        let originalQuality = preferences.videoRenderingQuality
        defer { preferences.videoRenderingQuality = originalQuality }
        func matches(_ quality: VideoRenderingQuality, engine: MPVEngine) -> Bool {
            // Compare actual engine properties to independent expected profiles.
            let expected = quality == .efficient
                ? ["scale": "bilinear", "cscale": "bilinear", "dscale": "bilinear", "sigmoid-upscaling": "no", "correct-downscaling": "no", "linear-downscaling": "no"]
                : ["scale": "lanczos", "cscale": "", "dscale": "hermite", "sigmoid-upscaling": "yes", "correct-downscaling": "yes", "linear-downscaling": "yes"]
            return expected.allSatisfy { engine.string($0.key) == $0.value }
        }
        checks["startupAppliesEfficientProfile"] = matches(.efficient, engine: model.engine)
        await settle(1)
        checks["callbackDrivenPlaybackHasPixels"] = model.engine.renderedVideo
        let initialFrames = model.engine.renderedFrames
        let initialStats = player_get_render_stats()
        await settle(2)
        let frames = model.engine.renderedFrames - initialFrames
        checks["callbackDrivenPlaybackKeeps24fpsCadence"] = frames >= 43 && frames <= 55
        if ProcessInfo.processInfo.environment["PLAYER_RENDER_STATS"] != nil {
            let stats = player_get_render_stats()
            checks["diagnosticsObserveRealDraws"] = stats.draw_calls > initialStats.draw_calls
            let queries = stats.timer_queries - initialStats.timer_queries
            checks["gpuTimingMatchesExplicitDiagnosticOptIn"] =
                ProcessInfo.processInfo.environment["PLAYER_MPV_GPU_TIMERS"] == "1" ? queries > 0 : queries == 0
        }
        if !model.paused { model.togglePause() }
        await settle(0.5)
        let pausedFrames = model.engine.renderedFrames
        await settle(1)
        checks["pausedSurfaceDoesNotKeepDrawing"] = model.engine.renderedFrames == pausedFrames
        model.seek(9, showFeedback: false)
        await settle(0.7)
        checks["pausedSeekRendersNewFrame"] = model.paused && abs(model.position - 9) < 0.2
            && model.engine.renderedFrames > pausedFrames
        let subtitleFrames = model.engine.renderedFrames
        model.engine.set("sub-visibility", "no")
        await settle(0.3)
        model.engine.set("sub-visibility", "yes")
        await settle(0.3)
        checks["pausedSubtitleChangeRedraws"] = model.engine.renderedFrames > subtitleFrames
        let exposedFrames = model.engine.renderedFrames
        video(in: window.contentView)?.needsDisplay = true
        await settle(0.3)
        checks["explicitExposureRedrawIsPreserved"] = model.engine.renderedFrames > exposedFrames
        let resizedFrames = model.engine.renderedFrames
        window.setContentSize(NSSize(width: 840, height: 560))
        window.contentView?.layoutSubtreeIfNeeded()
        await settle(0.5)
        checks["pausedResizeRedraws"] = model.engine.renderedFrames > resizedFrames
        model.togglePause()
        let resumedFrames = model.engine.renderedFrames
        await settle(1)
        checks["resumeRestartsRendering"] = model.engine.renderedFrames > resumedFrames + 18
        let beforeSwitch = model.engine.number("time-pos") ?? 0
        let playingFrames = model.engine.renderedFrames
        preferences.videoRenderingQuality = .highQuality
        await settle(0.7)
        checks["highQualityRestoresAllScalingOptions"] = matches(.highQuality, engine: model.engine)
        checks["qualitySwitchKeepsPlaybackMoving"] = !model.paused
            && (model.engine.number("time-pos") ?? 0) > beforeSwitch + 0.3
            && model.engine.renderedFrames > playingFrames + 10
        if let restarted = try? PlayerModel(metadataEnabled: false) {
            checks["newPlayerAppliesSelectedHighQuality"] = matches(.highQuality, engine: restarted.engine)
        } else { checks["newPlayerAppliesSelectedHighQuality"] = false }
        model.togglePause()
        await settle(0.4)
        for quality in [VideoRenderingQuality.efficient, .highQuality, .efficient] {
            let before = model.engine.renderedFrames
            let position = model.engine.number("time-pos") ?? 0
            preferences.videoRenderingQuality = quality
            await settle(0.4)
            checks["pausedQualitySwitchRedraws-\(quality.rawValue)"] = model.paused
                && matches(quality, engine: model.engine) && model.engine.renderedFrames > before
                && abs((model.engine.number("time-pos") ?? -1) - position) < 0.1
        }
        let idleFrames = model.engine.renderedFrames
        preferences.videoRenderingQuality = .efficient
        await settle(0.4)
        checks["unchangedQualityDoesNotRedraw"] = model.engine.renderedFrames == idleFrames
        preferences.videoRenderingQuality = .automatic
        await settle(0.4)
        checks["automaticUsesCurrentSystemPowerSource"] = matches(
            PowerSourceMonitor.readACPower() ? .highQuality : .efficient, engine: model.engine)
        var connected = true
        let simulatedPower = PowerSourceMonitor(readACPower: { connected }, observesChanges: false)
        if let automaticPlayer = try? PlayerModel(metadataEnabled: false, powerSource: simulatedPower) {
            checks["automaticStartupDoesNotShowQualityCard"] = automaticPlayer.indicator == nil
            checks["automaticStartsHighQualityOnAC"] = matches(.highQuality, engine: automaticPlayer.engine)
            connected = false; simulatedPower.refresh()
            checks["powerChangeWithoutMediaDoesNotShowQualityCard"] = automaticPlayer.indicator == nil
            checks["automaticSwitchesToEfficientOnBattery"] = matches(.efficient, engine: automaticPlayer.engine)
            connected = true; simulatedPower.refresh()
            checks["automaticRestoresHighQualityOnAC"] = matches(.highQuality, engine: automaticPlayer.engine)
            // Load the same fixture on a real, hidden surface so feedback uses
            // the normal loaded-media path, without changing the Mac's power source.
            let feedbackWindow = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 640, height: 360),
                                          styleMask: [.borderless], backing: .buffered, defer: false)
            feedbackWindow.contentView = VideoView(engine: automaticPlayer.engine)
            automaticPlayer.engine.set("mute", "yes")
            if let media = model.media { automaticPlayer.open(media) }
            for _ in 0..<40 { if automaticPlayer.loaded { break }; await settle(0.1) }
            checks["qualityFeedbackFixtureLoaded"] = automaticPlayer.loaded
            connected = false; simulatedPower.refresh()
            checks["unplugShowsEfficientCard"] = automaticPlayer.indicator?.text == "Efficient"
                && automaticPlayer.indicator?.symbol == "leaf.fill" && automaticPlayer.indicator?.progress == nil
            if !automaticPlayer.paused { automaticPlayer.togglePause() }
            connected = true; simulatedPower.refresh()
            checks["plugInShowsHighQualityCardWhilePaused"] = automaticPlayer.indicator?.text == "High Quality"
                && automaticPlayer.indicator?.symbol == "powerplug.fill"
            await settle(1.7)
            checks["qualityCardDismissesWhilePaused"] = automaticPlayer.indicator == nil
            simulatedPower.refresh()
            checks["unchangedPowerDoesNotShowQualityCard"] = automaticPlayer.indicator == nil
            checks["powerChangesPreserveAutomaticPreference"] = preferences.videoRenderingQuality == .automatic
            preferences.videoRenderingQuality = .efficient
            connected = false; simulatedPower.refresh()
            connected = true; simulatedPower.refresh()
            checks["manualEfficientIgnoresPowerChanges"] = matches(.efficient, engine: automaticPlayer.engine)
            checks["manualEfficientDoesNotShowQualityCard"] = automaticPlayer.indicator == nil
            preferences.videoRenderingQuality = .highQuality
            connected = false; simulatedPower.refresh()
            checks["manualHighQualityIgnoresBattery"] = matches(.highQuality, engine: automaticPlayer.engine)
            checks["manualHighQualityDoesNotShowQualityCard"] = automaticPlayer.indicator == nil
            preferences.videoRenderingQuality = .automatic
            checks["selectingAutomaticUsesLatestPowerSource"] = matches(.efficient, engine: automaticPlayer.engine)
            checks["selectingAutomaticDoesNotShowPowerChangeCard"] = automaticPlayer.indicator == nil
            checks["qualityFeedbackWindowStaysHidden"] = !feedbackWindow.isVisible
            automaticPlayer.shutdown {}
            feedbackWindow.contentView = nil
        } else { checks["automaticPlayerCreated"] = false }
        preferences.videoRenderingQuality = originalQuality
        checks["testWindowStaysHidden"] = !window.isVisible
        let data = try? JSONSerialization.data(withJSONObject: ["renderChecks": checks], options: [.prettyPrinted, .sortedKeys])
        if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"], let data {
            try? data.write(to: URL(fileURLWithPath: path))
        }
        NSApp.terminate(nil)
    }
}
