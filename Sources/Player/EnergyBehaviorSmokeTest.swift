import AppKit
import Combine
import MediaPlayer
import PlayerCore
import SwiftUI
import PlayerPresentation

private final class ClockChecks {
    var rootBuilds = 0
    var nativeCreations = 0
    var displayedPosition: Double = -1
}
private struct ClockLabel: NSViewRepresentable {
    let position: Double
    let checks: ClockChecks
    func makeNSView(context: Context) -> NSTextField { checks.nativeCreations += 1; return NSTextField(labelWithString: "") }
    func updateNSView(_ view: NSTextField, context: Context) {
        view.stringValue = String(position); checks.displayedPosition = position
    }
}
private struct ClockRoot: View {
    @Bindable var model: PlayerModel
    let checks: ClockChecks
    var enabled = true
    var body: some View {
        let _ = { checks.rootBuilds += 1 }()
        PlaybackProgressReader(progress: model.playbackProgress, enabled: enabled) {
            ClockLabel(position: model.position, checks: checks)
        }
    }
}

@MainActor
func runEnergyBehaviorSmokeTest(model: PlayerModel) {
    model.mpv.set("mute", "yes")
    Task { @MainActor in
        @MainActor func settle(_ seconds: Double = 0.35) async {
            try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
        }
        var checks: [String: Bool] = [:]
        let wakeup = RenderWakeup()
        var renderDeliveries = 0
        wakeup.onUpdate = { renderDeliveries += 1 }
        let workers = DispatchGroup()
        for _ in 0..<8 {
            workers.enter()
            DispatchQueue.global().async {
                for _ in 0..<100 { wakeup.schedule() }
                workers.leave()
            }
        }
        workers.wait()
        await settle(0.1)
        checks["renderCallbackBurstCoalesces"] = wakeup.counts.callbacks == 800 && renderDeliveries == 1
        wakeup.onUpdate = {
            renderDeliveries += 1
            if renderDeliveries == 2 { wakeup.schedule() }
        }
        wakeup.schedule()
        await settle(0.1)
        checks["renderCallbackDuringDeliveryIsNotLost"] = renderDeliveries == 3
        var retired: RenderWakeup? = RenderWakeup()
        var retiredDelivered = false
        retired?.onUpdate = { retiredDelivered = true }
        retired?.schedule()
        retired = nil
        await settle(0.1)
        checks["queuedRenderCallbackCanBeRetired"] = !retiredDelivered
        if let isolated = try? PlayerModel(metadataEnabled: false) {
            let clock = ClockChecks()
            let host = NSHostingView(rootView: ClockRoot(model: isolated, checks: clock))
            let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 200, height: 80), styleMask: [.borderless], backing: .buffered, defer: false)
            window.contentView = host
            await settle(); host.layoutSubtreeIfNeeded(); await settle()
            let rootBuilds = clock.rootBuilds
            var modelChanges = 0, ticks = 0
            // Observation reports once per change burst: three ticks between run-loop passes are one burst.
            let rootSubscription = ObservationProbe({
                _ = (isolated.media, isolated.paused, isolated.duration, isolated.loaded, isolated.tracks,
                     isolated.indicator?.text, isolated.notice, isolated.isSeeking, isolated.currentCueID)
            }) { modelChanges += 1 }
            let clockSubscription = ObservationProbe({ _ = isolated.playbackProgress.position }) { ticks += 1 }
            isolated.position = 1; await settle(0.02); isolated.position = 2; await settle(0.02); isolated.position = 3
            await settle(); host.layoutSubtreeIfNeeded(); await settle()
            checks["clockTicksDoNotPublishWholeModel"] = modelChanges == 0 && ticks == 3
            checks["clockUpdatesVisibleTimeWithoutRebuildingRoot"] = clock.displayedPosition == 3 && clock.rootBuilds == rootBuilds
            host.rootView = ClockRoot(model: isolated, checks: clock, enabled: false)
            await settle()
            isolated.position = 4; await settle()
            checks["hiddenClockStopsUpdating"] = clock.displayedPosition == 3
            host.rootView = ClockRoot(model: isolated, checks: clock)
            await settle(); host.layoutSubtreeIfNeeded()
            checks["reenablingClockKeepsNativeViewAndLatestTime"] = clock.nativeCreations == 1 && clock.displayedPosition == 4
            checks["unloadedModelHasNoSamplingTimer"] = !isolated.isSamplingPlayback
            checks["clockCheckWindowStaysHidden"] = !window.isVisible
            rootSubscription.cancel(); clockSubscription.cancel(); window.orderOut(nil)
            isolated.cues = (0..<1_000).map { SubtitleCue(id: $0, start: Double($0), end: Double($0) + 0.5, text: "Line \($0)") }
            let focusUpdates = isolated.transcriptFocusUpdateCount
            isolated.position = 100; isolated.position = 500
            isolated.sync = SubtitleSync(offset: 2)
            checks["hiddenTranscriptDoesNotTrackClockOrTimingEdits"] = isolated.transcriptFocusUpdateCount == focusUpdates
            isolated.showSubtitles = true
            checks["openingTranscriptImmediatelyUsesLatestTimeAndSync"] = isolated.currentCueID == 498 && isolated.activeCueIDs == [498]
            isolated.showSubtitles = false
            let hiddenFocusUpdates = isolated.transcriptFocusUpdateCount
            isolated.position = 10
            isolated.cues = [SubtitleCue(id: 2_000, start: 0, end: 1, text: "Replacement track")]
            checks["hiddenTranscriptReplacementDefersTracking"] = isolated.transcriptFocusUpdateCount == hiddenFocusUpdates
            isolated.showSubtitles = true
            checks["reopeningTranscriptRebuildsChangedTrackIndex"] = isolated.currentCueID == 2_000 && isolated.activeCueIDs == [2_000]
        } else { checks["isolatedModelCreated"] = false }
        for _ in 0..<80 { if model.loaded { break }; await settle(0.1) }
        checks["mediaLoaded"] = model.loaded
        let remote = MediaRemoteController(model: model, publishesToSystem: false)
        if !model.paused { model.togglePause() }
        model.seek(4, showFeedback: false)
        await settle(1)
        checks["pausedSeekSettlesWithoutPermanentPolling"] = model.paused && abs(model.position - 4) < 0.1 && !model.isSamplingPlayback
        let sampleCount = model.sampleCount, saves = model.saveCount
        await settle(16)
        checks["pausedPlaybackDoesNotPoll"] = model.sampleCount == sampleCount && !model.isSamplingPlayback
        checks["pausedUnchangedProgressIsNotSavedAgain"] = model.saveCount == saves
        model.mpv.set("pause", "no")
        await settle(0.7)
        checks["engineResumeRestartsClock"] = !model.paused && model.isSamplingPlayback && model.position > 4.1
        let refreshes = remote.refreshCount, position = model.position
        let stateQueries = model.mpv.playbackStateQueryCount, positionQueries = model.mpv.positionQueryCount
        await settle(1)
        checks["normalPlaybackDoesNotRepublishNowPlaying"] = model.position > position + 0.5 && remote.refreshCount == refreshes
        checks["normalPlaybackOnlyQueriesThePosition"] = model.mpv.playbackStateQueryCount == stateQueries
            && model.mpv.positionQueryCount > positionQueries
        checks["cachedDurationMatchesLoadedFile"] = model.mpv.playbackState.duration == model.duration && model.duration > 0
        model.mpv.set("pause", "yes")
        await settle()
        checks["enginePauseStopsClock"] = model.paused && !model.isSamplingPlayback && remote.state == .paused
        model.seek(8, showFeedback: false)
        await settle(0.7)
        checks["pausedSeekRefreshesNowPlaying"] = abs((remote.info?[MPNowPlayingInfoPropertyElapsedPlaybackTime] as? Double ?? -1) - model.position) < 0.1
        let before = model.position
        model.stepFrame(backward: false)
        await settle(0.7)
        checks["frameStepUpdatesPositionAndStopsClock"] = model.position > before && model.paused && !model.isSamplingPlayback
        checks["frameStepRefreshesNowPlaying"] = abs((remote.info?[MPNowPlayingInfoPropertyElapsedPlaybackTime] as? Double ?? -1) - model.position) < 0.01
        model.stepFrame(backward: true)
        await settle(0.7)
        checks["backwardFrameStepSettles"] = abs(model.position - before) < 0.06 && model.paused && !model.isSamplingPlayback
        model.showHistory(); await settle()
        checks["historyHasNoSamplingTimer"] = !model.isSamplingPlayback
        remote.stop()
        if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
           let data = try? JSONSerialization.data(withJSONObject: ["energyChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
            try? data.write(to: URL(fileURLWithPath: path))
        }
        NSApp.terminate(nil)
    }
}
