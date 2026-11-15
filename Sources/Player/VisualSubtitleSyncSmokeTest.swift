import AppKit
import PlayerCore

@MainActor
func runVisualSubtitleSyncSmokeTest(model: PlayerModel, window: NSWindow) {
    Task { @MainActor in
        func settle(_ seconds: Double = 0.3) async {
            try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
            window.contentView?.layoutSubtreeIfNeeded()
        }
        func canvas(_ view: NSView?) -> SubtitleTimelineCanvas? {
            if let found = view as? SubtitleTimelineCanvas { return found }
            for child in view?.subviews ?? [] { if let found = canvas(child) { return found } }
            return nil
        }
        func finish(_ checks: [String: Bool]) {
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: ["visualSyncChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
        model.volume = 0; model.engine.validateFrames = true
        for _ in 0..<60 { if model.loaded { break }; await settle(0.1) }
        guard let track = model.subtitleTracks.first, let media = model.media else { finish(["loadedSubtitleTrack": false]); return }
        model.chooseSubtitle(track.id, showFeedback: false)
        for _ in 0..<40 { if !model.cues.isEmpty { break }; await settle(0.1) }
        guard let cue = model.cues.first else { finish(["loadedSubtitleCues": false]); return }
        if !model.paused { model.togglePause() }
        model.seek(8, showFeedback: false)
        model.applyVisualSubtitleSync(.init(offset: 0, rate: 1.02))
        model.showSubtitles = true; model.showVisualSubtitleSync = true
        await settle(0.08)
        let opensSmoothly = NSWorkspace.shared.accessibilityDisplayShouldReduceMotion
            || (model.visualSubtitlePanelVisibility.progress > 0 && model.visualSubtitlePanelVisibility.progress < 1)
        await settle(0.5)
        guard let timeline = canvas(window.contentView) else { finish(["visualTimelineAvailable": false]); return }
        var checks: [String: Bool] = ["visualDrawerAnimatesOpen": opensSmoothly,
                                     "videoRendersWithVisualEditor": model.engine.rendererReady && model.engine.renderedVideo,
                                     "bothSyncViewsCoexist": model.showSubtitles && model.showVisualSubtitleSync
                                     && timeline.bounds.width >= 750 && model.subtitlePanelVisibility.progress == 1]
        let provider = SubtitleWaveformProvider()
        let audio = model.audioTracks.first { $0.id == model.selectedAudioID }
        provider.load(media: media, track: audio, start: 0, span: 30, audioDelay: 0.5)
        for _ in 0..<60 { if !provider.loading { break }; await settle(0.1) }
        checks["selectedAudioDecodesToWaveform"] = provider.waveform?.peaks.isEmpty == false && (provider.waveform?.peaks.max() ?? 0) > 0
        checks["waveformAccountsForAudioDelay"] = provider.waveform?.start == 0.5
        let initialDecodes = provider.decodeRequestCount
        let initialPeaks = provider.waveform?.peaks
        for step in 0..<40 {
            provider.load(media: media, track: audio, start: Double(step) * 0.1, span: 20, audioDelay: 0.5)
        }
        checks["panningWithinBufferDoesNotReloadOrClearAudio"] = provider.waveform?.peaks == initialPeaks
            && !provider.loading && provider.decodeRequestCount == initialDecodes
        for step in 0..<40 {
            provider.load(media: media, track: audio, start: Double(step) * 0.1, span: 120, audioDelay: 0.5)
        }
        checks["zoomKeepsExistingWaveformWhileLoading"] = provider.waveform?.peaks == initialPeaks && provider.loading
        for _ in 0..<60 { if !provider.loading { break }; await settle(0.1) }
        checks["scrollBurstCoalescesIntoOneDecode"] = provider.decodeRequestCount == initialDecodes + 1 && provider.message == nil
        let bufferedDecodes = provider.decodeRequestCount
        provider.load(media: media, track: audio, start: 1000, span: 30, audioDelay: 0.5)
        provider.load(media: media, track: audio, start: 0, span: 30, audioDelay: 0.5)
        await settle()
        checks["returningToCachedAudioCancelsPendingDecode"] = !provider.loading && provider.message == nil
            && provider.waveform != nil && provider.decodeRequestCount == bufferedDecodes
        provider.load(media: media, track: audio, start: 2, span: 5, audioDelay: 0)
        provider.load(media: media, track: nil, start: 0, span: 30, audioDelay: 0)
        await settle()
        checks["staleWaveformCannotReplaceMissingAudioState"] = !provider.loading && provider.waveform == nil && provider.message != nil

        let beforeZoom = timeline.visibleRange
        timeline.handleScroll(deltaX: 0, deltaY: 60, precise: true, command: true, anchor: 0.25)
        await settle(0.1)
        let zoomed = timeline.visibleRange
        checks["commandScrollZoomsAroundPointerWithoutSeeking"] = zoomed.span < beforeZoom.span
            && abs(zoomed.start + zoomed.span * 0.25 - (beforeZoom.start + beforeZoom.span * 0.25)) < 0.001
            && abs(model.position - 8) < 0.1
        timeline.handleScroll(deltaX: 40, deltaY: 0, precise: true, command: false, anchor: 0.5)
        await settle(0.1)
        checks["sidewaysScrollPansWithoutChangingZoom"] = timeline.visibleRange.start > zoomed.start
            && timeline.visibleRange.span == zoomed.span && abs(model.position - 8) < 0.1
        timeline.handleScroll(deltaX: 0, deltaY: -60, precise: true, command: true, anchor: 0.25)
        await settle()

        func event(_ type: NSEvent.EventType, _ point: NSPoint, option: Bool = true, command: Bool = false) -> NSEvent {
            let flags: NSEvent.ModifierFlags = (option ? NSEvent.ModifierFlags.option : []).union(command ? .command : [])
            return NSEvent.mouseEvent(with: type, location: timeline.convert(point, to: nil), modifierFlags: flags,
                timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber, context: nil,
                eventNumber: 0, clickCount: 1, pressure: 1)!
        }
        func point() -> NSPoint { NSPoint(x: (model.sync.videoTime(for: cue.start) + 0.5) / 30 * timeline.bounds.width, y: 102) }
        func cursorPoint(_ seconds: Double, y: CGFloat = 56) -> NSPoint {
            NSPoint(x: (seconds - timeline.visibleRange.start) / timeline.visibleRange.span * timeline.bounds.width, y: y)
        }
        let unchangedTiming = model.sync
        timeline.mouseDown(with: event(.leftMouseDown, cursorPoint(model.position)))
        timeline.mouseDragged(with: event(.leftMouseDragged, cursorPoint(6)))
        checks["cursorDragUpdatesPositionImmediately"] = model.isSeeking && model.paused && abs(model.position - 6) < 0.1
        for _ in 0..<12 {
            if abs((model.engine.number("time-pos") ?? -1) - 6) < 0.15 { break }
            await settle(0.05)
        }
        checks["cursorDragPreviewsSeekWhileHeld"] = model.isSeeking && model.paused
            && abs(model.position - 6) < 0.1 && abs((model.engine.number("time-pos") ?? -1) - 6) < 0.15
        timeline.mouseUp(with: event(.leftMouseUp, cursorPoint(6))); await settle()
        checks["cursorReleasePreservesPausedState"] = !model.isSeeking && model.paused && abs(model.position - 6) < 0.1
        model.seek(3, showFeedback: false); await settle()
        timeline.mouseDown(with: event(.leftMouseDown, cursorPoint(3, y: 102)))
        timeline.mouseDragged(with: event(.leftMouseDragged, cursorPoint(4, y: 102)))
        timeline.mouseUp(with: event(.leftMouseUp, cursorPoint(4, y: 102))); await settle()
        checks["cursorOverSubtitleSeeksWithoutShiftingTrack"] = abs(model.position - 4) < 0.1 && model.sync == unchangedTiming
        timeline.mouseDown(with: event(.leftMouseDown, cursorPoint(4)))
        timeline.mouseDragged(with: event(.leftMouseDragged, NSPoint(x: -100, y: 56)))
        checks["cursorDragClampsAtVisibleStart"] = model.position == 0
        timeline.cancelOperation(nil); await settle()
        checks["escapeRestoresCursorDragOrigin"] = !model.isSeeking && model.paused && abs(model.position - 4) < 0.1
        model.togglePause(); await settle(0.15)
        timeline.mouseDown(with: event(.leftMouseDown, cursorPoint(model.position)))
        timeline.mouseDragged(with: event(.leftMouseDragged, cursorPoint(10)))
        timeline.mouseUp(with: event(.leftMouseUp, cursorPoint(10))); await settle(0.25)
        checks["cursorReleaseResumesPreviouslyPlayingVideo"] = !model.isSeeking && !model.paused && model.position >= 10 && model.position < 11
        model.togglePause()
        // Starting on the waveform should support the same continuous scrub.
        timeline.mouseDown(with: event(.leftMouseDown, cursorPoint(5)))
        timeline.mouseDragged(with: event(.leftMouseDragged, cursorPoint(8)))
        timeline.mouseUp(with: event(.leftMouseUp, cursorPoint(8))); await settle()
        checks["waveformDragAlsoSeeks"] = model.paused && !model.isSeeking && abs(model.position - 8) < 0.1 && model.sync == unchangedTiming
        let original = model.sync
        let origin = point(), target = NSPoint(x: origin.x + timeline.bounds.width / 30 * 1.5, y: origin.y)
        timeline.mouseDown(with: event(.leftMouseDown, origin))
        timeline.mouseDragged(with: event(.leftMouseDragged, target))
        checks["dragPreviewDoesNotPersistTiming"] = model.sync == original && model.engine.number("sub-delay") == original.offset
        timeline.mouseUp(with: event(.leftMouseUp, target)); await settle()
        checks["dragShiftsWholeTrackWithoutChangingRate"] = abs(model.sync.offset - 1.5) < 0.001 && model.sync.rate == original.rate
            && abs((model.engine.number("sub-delay") ?? -1) - 1.5) < 0.001
            && model.transcriptRows.allSatisfy { row in model.cues.first(where: { $0.id == row.id }).map { abs(row.time - model.sync.videoTime(for: $0.start)) < 0.001 } ?? false }
        checks["dragSavesPerTrackTiming"] = RecordStore().load(for: media).syncByTrack[track.key] == model.sync
        checks["dragPreservesPauseAndPlaybackPosition"] = model.paused && abs(model.position - 8) < 0.1
        model.undoVisualSubtitleSync(); await settle()
        checks["undoRestoresPreviousTimingAndDrift"] = model.sync == original && !model.canUndoVisualSubtitleSync
        if model.cues.count >= 3 {
            let second = model.cues[1], last = model.cues[2]
            let scopeOrigin = cursorPoint(original.videoTime(for: second.start) + 1, y: 102)
            let scopeTarget = NSPoint(x: scopeOrigin.x + timeline.bounds.width / 30 * 1.5, y: 102)
            timeline.mouseDown(with: event(.leftMouseDown, scopeOrigin, command: true))
            timeline.mouseDragged(with: event(.leftMouseDragged, scopeTarget, command: true))
            checks["commandDragPreviewsWithoutSaving"] = model.sync == original && model.selectedCueID == second.id
            timeline.mouseUp(with: event(.leftMouseUp, scopeTarget, command: true)); await settle()
            let scoped = model.sync
            checks["commandDragOnlyMovesCurrentAndLater"] = scoped.offset == original.offset && scoped.rate == original.rate
                && scoped.videoTime(for: cue.start) == original.videoTime(for: cue.start)
                && abs(scoped.videoTime(for: second.start) - original.videoTime(for: second.start) - 1.5) < 0.001
                && abs(scoped.videoTime(for: last.start) - original.videoTime(for: last.start) - 1.5) < 0.001
            checks["commandDragKeepsTrackIdentityAndSaves"] = model.selectedSubtitleID == track.id && model.subtitleTracks.count == 2
                && RecordStore().load(for: media).syncByTrack[track.key] == scoped
            model.undoVisualSubtitleSync(); await settle()
            checks["undoFollowingShiftRestoresEarlierAndLaterTiming"] = model.sync == original
                && Int(model.engine.number("sid") ?? -1) == track.id
            model.applyVisualSubtitleSync(scoped); await settle()
            model.seek(9, showFeedback: false); await settle()
            checks["playbackDoesNotShowShiftedLineAtOldTime"] = (model.engine.string("sub-text") ?? "").isEmpty
            model.seek(10.5, showFeedback: false); await settle()
            checks["playbackShowsShiftedLineAtNewTime"] = model.engine.string("sub-text")?.contains(second.plainText) == true
            let allOrigin = point(), allTarget = NSPoint(x: allOrigin.x + timeline.bounds.width / 30 * 0.5, y: 102)
            timeline.mouseDown(with: event(.leftMouseDown, allOrigin))
            timeline.mouseDragged(with: event(.leftMouseDragged, allTarget))
            timeline.mouseUp(with: event(.leftMouseUp, allTarget)); await settle()
            checks["plainDragPreservesFollowingShifts"] = model.sync.shifts == scoped.shifts
                && abs(model.sync.offset - scoped.offset - 0.5) < 0.001
            model.undoVisualSubtitleSync(); await settle()
            checks["undoWholeTrackShiftRestoresFollowingCorrection"] = model.sync == scoped
            let cancelPoint = cursorPoint(scoped.videoTime(for: second.start) + 2, y: 102)
            timeline.mouseDown(with: event(.leftMouseDown, cancelPoint, command: true))
            timeline.mouseDragged(with: event(.leftMouseDragged, NSPoint(x: cancelPoint.x + 50, y: 102), command: true))
            timeline.cancelOperation(nil)
            checks["escapeCancelsFollowingShift"] = model.sync == scoped && !timeline.isDragging
            if let other = model.subtitleTracks.first(where: { $0.id != track.id }) {
                model.chooseSubtitle(other.id, showFeedback: false); await settle()
                checks["followingShiftDoesNotLeakIntoOtherTrack"] = model.sync.shifts.isEmpty
                    && Int(model.engine.number("sid") ?? -1) == other.id
                model.chooseSubtitle(track.id, showFeedback: false)
                for _ in 0..<40 { if !model.cues.isEmpty { break }; await settle(0.05) }
                await settle()
                checks["trackSwitchRestoresFollowingShiftForPlayback"] = model.sync == scoped
                    && model.engine.string("sub-text")?.contains(second.plainText) == true
            }
            model.open(media)
            for _ in 0..<60 { if model.loaded && !model.cues.isEmpty { break }; await settle(0.05) }
            if !model.paused { model.togglePause() }
            model.seek(10.5, showFeedback: false); await settle()
            checks["reopeningRestoresFollowingShiftForPlayback"] = model.sync == scoped
                && model.engine.string("sub-text")?.contains(second.plainText) == true
            model.applyVisualSubtitleSync(original); await settle()
            checks["removingFollowingShiftRestoresOriginalEngineTrack"] = Int(model.engine.number("sid") ?? -1) == model.selectedSubtitleID
            checks["removingFollowingShiftRemovesTemporaryTrack"] = model.engine.tracks().filter { ($0["type"] as? String) == "sub" }.count == 2
            checks["removingFollowingShiftRestoresEngineRate"] = abs((model.engine.number("sub-speed") ?? 0) - original.rate) < 0.00001
            model.seek(8, showFeedback: false); await settle()
        }
        let cancelOrigin = point()
        timeline.mouseDown(with: event(.leftMouseDown, cancelOrigin))
        timeline.mouseDragged(with: event(.leftMouseDragged, NSPoint(x: cancelOrigin.x + 50, y: 102)))
        timeline.cancelOperation(nil)
        timeline.mouseUp(with: event(.leftMouseUp, cancelOrigin))
        checks["escapeCancelsUncommittedDrag"] = model.sync == original
        let snapOrigin = point()
        let snapOffset = model.position - cue.start * original.rate
        let snapTarget = NSPoint(x: snapOrigin.x + (snapOffset - 0.03) / 30 * timeline.bounds.width, y: 102)
        timeline.mouseDown(with: event(.leftMouseDown, snapOrigin, option: false))
        timeline.mouseDragged(with: event(.leftMouseDragged, snapTarget, option: false))
        timeline.mouseUp(with: event(.leftMouseUp, snapTarget, option: false)); await settle()
        checks["dragSnapsSubtitleStartToPlayhead"] = abs(model.sync.videoTime(for: cue.start) - model.position) < 0.001
        model.undoVisualSubtitleSync(); await settle()
        window.makeFirstResponder(timeline)
        let key = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: [], timestamp: 0,
            windowNumber: window.windowNumber, context: nil, characters: "\u{f703}", charactersIgnoringModifiers: "\u{f703}", isARepeat: false, keyCode: 124)!
        NSApp.sendEvent(key); await settle()
        checks["timelineArrowAdjustsTimingWithoutSeeking"] = abs(model.sync.offset - 0.1) < 0.001 && abs(model.position - 8) < 0.1
        if let other = model.subtitleTracks.first(where: { $0.id != track.id }) {
            let start = point()
            timeline.mouseDown(with: event(.leftMouseDown, start))
            timeline.mouseDragged(with: event(.leftMouseDragged, NSPoint(x: start.x + 80, y: 102)))
            model.chooseSubtitle(other.id, showFeedback: false)
            let otherSync = model.sync
            timeline.mouseUp(with: event(.leftMouseUp, start))
            checks["switchingTracksCancelsDragAndUndo"] = model.sync == otherSync && !model.canUndoVisualSubtitleSync
            model.chooseSubtitle(track.id, showFeedback: false); await settle()
        }
        model.isFullscreen = true; await settle()
        checks["visualSyncAvailableInFullscreen"] = canvas(window.contentView) != nil && model.showSubtitles
        if let directory = ProcessInfo.processInfo.environment["PLAYER_UI_SCREENSHOT_DIR"], let view = window.contentView,
           let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
            try? FileManager.default.createDirectory(atPath: directory, withIntermediateDirectories: true)
            view.cacheDisplay(in: view.bounds, to: bitmap)
            try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: directory).appendingPathComponent("visual-subtitle-sync.png"))
        }
        window.setContentSize(NSSize(width: 800, height: 540)); await settle()
        checks["visualTimelineFitsMinimumWindow"] = window.contentView.map { view in
            canvas(view).map { view.bounds.contains($0.convert($0.bounds, to: view)) } ?? false
        } ?? false
        if let directory = ProcessInfo.processInfo.environment["PLAYER_UI_SCREENSHOT_DIR"], let view = window.contentView,
           let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
            view.cacheDisplay(in: view.bounds, to: bitmap)
            try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: directory).appendingPathComponent("visual-subtitle-sync-small.png"))
        }
        let styledFile = media.deletingLastPathComponent().appendingPathComponent("visual-sync-styled.ass")
        let styledSource = """
        [Script Info]
        ScriptType: v4.00+
        PlayResX: 960
        PlayResY: 540
        [V4+ Styles]
        Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
        Style: Default,Arial,30,&H0000FFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1
        [Events]
        Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
        Dialogue: 0,0:00:02.00,0:00:12.00,Default,,0,0,0,,Earlier overlap
        Dialogue: 0,0:00:08.00,0:00:12.00,Default,,0,0,0,,{\\b1}Styled later line
        """
        try? styledSource.write(to: styledFile, atomically: true, encoding: .utf8)
        model.addSubtitle(styledFile)
        for _ in 0..<40 { if model.cues.count == 2 { break }; await settle(0.05) }
        let styledTrackID = model.selectedSubtitleID
        var styledSync = model.sync
        styledSync.shiftFollowing(from: 8, by: 2)
        model.applyVisualSubtitleSync(styledSync); await settle()
        let rendered = model.engine.tracks().first { ($0["type"] as? String) == "sub" && ($0["selected"] as? Bool) == true }
        let renderedFile = (rendered?["external-filename"] as? String).map { URL(fileURLWithPath: $0) }
        let renderedSource = renderedFile.flatMap { try? String(contentsOf: $0) }
        checks["followingShiftPreservesASSStylesAndEarlierOverlap"] = renderedSource == (try? ASSExport.retime(styledSource, sync: styledSync))
            && renderedSource?.contains("0:00:02.00,0:00:12.00") == true
            && model.selectedSubtitleID == styledTrackID
        model.seek(10.5, showFeedback: false); await settle()
        checks["followingShiftPlaysExternalStyledSubtitles"] = model.engine.string("sub-text")?.contains("Styled later line") == true
        model.undoVisualSubtitleSync(); await settle()
        checks["undoStyledShiftRestoresOriginalFile"] = Int(model.engine.number("sid") ?? -1) == styledTrackID
            && renderedFile.map { !FileManager.default.fileExists(atPath: $0.path) } == true
        model.showVisualSubtitleSync = false
        await settle(0.08)
        checks["visualDrawerRemainsPresentWhileClosing"] = NSWorkspace.shared.accessibilityDisplayShouldReduceMotion
            || (model.visualSubtitlePanelVisibility.progress > 0 && model.visualSubtitlePanelVisibility.progress < 1 && canvas(window.contentView) != nil)
        model.showVisualSubtitleSync = true
        let reversal = model.visualSubtitlePanelVisibility.progress
        model.showVisualSubtitleSync = false
        checks["visualDrawerReversesWithoutJumping"] = NSWorkspace.shared.accessibilityDisplayShouldReduceMotion
            || model.visualSubtitlePanelVisibility.progress == reversal
        await settle()
        checks["closingVisualEditorKeepsOriginalPanel"] = model.showSubtitles && canvas(window.contentView) == nil
        checks["closingVisualEditorReleasesKeyboardFocus"] = !(window.firstResponder is SubtitleTimelineCanvas)
        model.isFullscreen = false
        checks["headlessKeepsAllWindowsHidden"] = !NSApp.windows.contains(where: { $0.isVisible })
        finish(checks)
    }
}
