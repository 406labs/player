import AppKit
import SwiftUI
import PlayerCore
import PlayerPresentation

@MainActor
func runClipExportSmokeTest(model: PlayerModel, window: NSWindow) {
    Task { @MainActor in
        func settle() async { try? await Task.sleep(nanoseconds: 200_000_000) }
        func finish(_ checks: [String: Bool]) {
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: ["clipExportChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
        model.volume = 0
        model.mpv.validateFrames = true
        for _ in 0..<50 { if model.loaded { break }; await settle() }
        guard model.loaded, let media = model.media else { finish(["loaded": false]); return }
        if !model.paused { model.togglePause() }
        let exporter = model.clipExporter
        var checks = ["exportAvailable": model.canExportClip]
        model.seek(2); await settle(); model.markClipStart()
        model.seek(6); await settle(); model.markClipEnd()
        if let track = model.audioTracks.last { model.chooseAudio(track.id, showFeedback: false) }
        if let first = model.subtitleTracks.first {
            model.chooseSubtitle(first.id, showFeedback: false); model.nudge(0.5)
        }
        if let last = model.subtitleTracks.last { model.chooseSubtitle(last.id, showFeedback: false) }
        model.openClipExport()
        await settle()
        checks["editorIsInlineAndPausesPlayback"] = window.attachedSheet == nil && model.showClipExport && model.paused
        checks["timestampsAreReadable"] = ClipExportController.time(1714.796) == "28:34.796"
        checks["subtitleDefaultsToCurrentTrack"] = exporter.subtitleID == model.selectedSubtitleID && exporter.subtitleID != 0
        if let first = model.subtitleTracks.first {
            exporter.subtitleID = first.id
            let selected = try? exporter.request(directory: media.deletingLastPathComponent())
            checks["subtitleSelectorUsesChosenTrackAndSavedTiming"] = selected?.subtitle?.stream == first.streamIndex
                && selected?.subtitle?.sync.offset == 0.5
            checks["exportSubtitleChoiceDoesNotChangePlayback"] = model.selectedSubtitleID == model.subtitleTracks.last?.id
            exporter.subtitleID = 0
            checks["subtitlesCanBeOmitted"] = (try? exporter.request(directory: media.deletingLastPathComponent()))?.subtitle == nil
            exporter.subtitleID = first.id
        }
        checks["markedRangeReachesExport"] = abs((PlaybackNavigation.time(exporter.startText) ?? -1) - 2) < 0.1
            && abs((PlaybackNavigation.time(exporter.endText) ?? -1) - 6) < 0.1
        checks["allFourOutputModesAvailable"] = exporter.source?.modes == ClipExportMode.allCases
        checks["selectedAudioCaptured"] = exporter.source?.audioStream == model.audioTracks.last?.streamIndex
        let fileMenu = NSApp.mainMenu?.items.first(where: { $0.title == "File" })?.submenu
        let playback = NSApp.mainMenu?.items.first(where: { $0.title == "Playback" })?.submenu
        checks["exportAndMarkShortcutsRegistered"] = fileMenu?.items.contains(where: { $0.title == "Export Clip…" && $0.keyEquivalent == "e" && $0.keyEquivalentModifierMask == [.command, .option] }) == true
            && playback?.items.contains(where: { $0.title == "Mark Clip Start" && $0.keyEquivalent == "[" && $0.keyEquivalentModifierMask == [.option] }) == true
            && playback?.items.contains(where: { $0.title == "Mark Clip End" && $0.keyEquivalent == "]" && $0.keyEquivalentModifierMask == [.option] }) == true
        exporter.mode = .separate
        func canvas(in view: NSView?) -> ClipRangeCanvas? {
            guard let view else { return nil }
            return view as? ClipRangeCanvas ?? view.subviews.compactMap { canvas(in: $0) }.first
        }
        window.contentView?.layoutSubtreeIfNeeded()
        if let timeline = canvas(in: window.contentView) {
            func mouse(_ kind: NSEvent.EventType, time: Double, y: Double) -> NSEvent {
                let point = timeline.convert(NSPoint(x: timeline.x(for: time), y: y), to: nil)
                return NSEvent.mouseEvent(with: kind, location: point, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime,
                                         windowNumber: window.windowNumber, context: nil, eventNumber: 0, clickCount: 1, pressure: 1)!
            }
            timeline.mouseDown(with: mouse(.leftMouseDown, time: 2, y: timeline.trackRect.midY))
            timeline.mouseDragged(with: mouse(.leftMouseDragged, time: 3, y: timeline.trackRect.midY))
            timeline.mouseUp(with: mouse(.leftMouseUp, time: 3, y: timeline.trackRect.midY))
            await settle()
            checks["startHandleTrimsAndSeeksVideo"] = abs((exporter.selection?.start ?? -1) - 3) < 0.05 && model.paused && !model.isSeeking && abs(model.position - 3) < 0.15
            timeline.mouseDown(with: mouse(.leftMouseDown, time: 6, y: timeline.trackRect.midY))
            timeline.mouseUp(with: mouse(.leftMouseUp, time: 5.5, y: timeline.trackRect.midY))
            await settle()
            checks["endHandleTrimsAndPreviewsLastFrame"] = abs((exporter.selection?.end ?? -1) - 5.5) < 0.05 && abs(model.position - (5.5 - model.clipFrameStep)) < 0.15
            let length = exporter.selection?.length ?? 0
            timeline.mouseDown(with: mouse(.leftMouseDown, time: 4, y: timeline.trackRect.minY + 1))
            timeline.mouseUp(with: mouse(.leftMouseUp, time: 5, y: timeline.trackRect.minY + 1))
            await settle()
            checks["movingRangePreservesLength"] = abs((exporter.selection?.length ?? 0) - length) < 0.01 && abs((exporter.selection?.start ?? -1) - 4) < 0.05
            for _ in 0..<15 { if timeline.loadedFrameCount > 0 { break }; await settle() }
            checks["filmstripLoadsRealFrames"] = timeline.loadedFrameCount > 0
        } else { checks["timelineExists"] = false }
        let span = exporter.viewport.upperBound - exporter.viewport.lowerBound
        exporter.zoom(0.5)
        checks["timelineZooms"] = exporter.viewport.upperBound - exporter.viewport.lowerBound < span
        exporter.pan(to: 1)
        checks["timelinePansToFileEnd"] = abs(exporter.viewport.upperBound - model.duration) < 0.001
        exporter.fitSelection(); await settle()
        if let timeline = canvas(in: window.contentView) {
            let range = exporter.viewport, selection = exporter.selection, position = model.position
            timeline.handleScroll(deltaX: 120, deltaY: 1, precise: true, command: false, anchor: 0.5)
            checks["scrollPansWithoutChangingSelectionOrPlayback"] = exporter.viewport.lowerBound > range.lowerBound
                && exporter.selection == selection && model.position == position
            await settle()
            let panned = exporter.viewport
            timeline.handleScroll(deltaX: 0, deltaY: -60, precise: true, command: false, anchor: 0.5)
            checks["verticalScrollAlsoPans"] = exporter.viewport.lowerBound < panned.lowerBound
            await settle()
            let beforeZoom = exporter.viewport
            timeline.handleScroll(deltaX: 0, deltaY: 10, precise: true, command: true, anchor: 0.5)
            checks["commandScrollZooms"] = exporter.viewport != beforeZoom && exporter.selection == selection
        }
        exporter.setSelection(ClipSelection(start: 2, end: 2.75, duration: model.duration)!)
        await settle()
        model.previewClip()
        for _ in 0..<20 { await settle(); if !model.isPreviewingClip { break } }
        checks["previewStopsAtSelectedEnd"] = model.paused && !model.isPreviewingClip && abs(model.position - (2.75 - model.clipFrameStep)) < 0.15
        PlayerPreferences.shared.nextFileBehavior = .always
        exporter.setSelection(ClipSelection(start: model.duration - 0.7, end: model.duration, duration: model.duration)!)
        await settle(); model.previewClip()
        for _ in 0..<20 { await settle(); if !model.isPreviewingClip { break } }
        checks["previewDoesNotOpenNextEpisodeAtEOF"] = model.media == media && model.paused && model.nextFilePrompt == nil
        PlayerPreferences.shared.nextFileBehavior = .ask
        exporter.setSelection(ClipSelection(start: 2, end: 6, duration: model.duration)!)
        exporter.fitSelection(); model.seek(2, showFeedback: false)
        window.setContentSize(NSSize(width: 800, height: 540)); await settle()
        window.contentView?.layoutSubtreeIfNeeded()
        checks["editorFitsMinimumWindow"] = (window.contentView?.fittingSize.width ?? 0) <= 801
            && (window.contentView?.fittingSize.height ?? 0) <= 541
        window.setContentSize(NSSize(width: 1120, height: 740)); await settle()
        checks["windowRemainsResizableAfterTrimming"] = abs((window.contentView?.bounds.height ?? 0) - 740) < 1
        let renderedFrames = model.mpv.renderedFrames
        model.previewClip()
        model.isFullscreen = true; await settle()
        checks["fullscreenKeepsInlineEditor"] = canvas(in: window.contentView) != nil && window.attachedSheet == nil
        model.isFullscreen = false; await settle()
        checks["videoKeepsRenderingWhileTrimming"] = model.mpv.renderedFrames > renderedFrames
        model.stopClipPreview()
        func videoContainer(in view: NSView?) -> VideoContainer? {
            guard let view else { return nil }
            return view as? VideoContainer ?? view.subviews.compactMap { videoContainer(in: $0) }.first
        }
        if let viewport = videoContainer(in: window.contentView),
           let item = fileMenu?.items.first(where: { $0.keyEquivalent == "e" }), let action = item.action {
            let retainedCanvas = canvas(in: window.contentView)
            let subtitleID = exporter.subtitleID
            var shortcutToggles = true, stable = true, smooth = true, windowStable = true
            for fullscreen in [false, true] {
                model.isFullscreen = fullscreen; await settle()
                for visible in [false, true] {
                    var heights: [CGFloat] = []
                    let initialHeight = viewport.bounds.height, backing = viewport.video.bounds.size
                    let windowSize = window.frame.size
                    viewport.onViewportChanged = { size in
                        heights.append(size.height)
                        if viewport.animatingResize { stable = stable && viewport.video.bounds.size == backing }
                    }
                    NSApp.sendAction(action, to: item.target, from: item)
                    shortcutToggles = shortcutToggles && model.showClipExport == visible
                    try? await Task.sleep(nanoseconds: 350_000_000)
                    let finalHeight = viewport.bounds.height
                    windowStable = windowStable && window.frame.size == windowSize
                    let intermediate = Set(heights.filter { $0 > min(initialHeight, finalHeight) + 1 && $0 < max(initialHeight, finalHeight) - 1 })
                    smooth = smooth && abs(finalHeight - initialHeight) > 100
                        && (NSWorkspace.shared.accessibilityDisplayShouldReduceMotion || intermediate.count >= 3)
                }
            }
            viewport.onViewportChanged = nil
            checks["shortcutTogglesPaneBothWays"] = shortcutToggles
            checks["paneAnimatesInWindowAndFullscreen"] = smooth
            checks["paneAnimationKeepsVideoBackingStable"] = stable
            checks["paneAnimationKeepsWindowSizeStable"] = windowStable
            checks["paneReopeningRetainsCanvasAndRange"] = canvas(in: window.contentView) === retainedCanvas
                && exporter.selection?.start == 2 && exporter.selection?.end == 6
            exporter.subtitleID = subtitleID; exporter.mode = .separate
            model.isFullscreen = false; await settle()
        } else { checks["paneAnimationSetup"] = false }
        let host = window.contentView!
        host.layoutSubtreeIfNeeded()
        if let path = ProcessInfo.processInfo.environment["PLAYER_CLIP_PREVIEW"],
           let bitmap = host.bitmapImageRepForCachingDisplay(in: host.bounds) {
            host.cacheDisplay(in: host.bounds, to: bitmap)
            try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
        }
        let folder = media.deletingLastPathComponent()
        exporter.start(directory: folder)
        checks["exportRunsInBackground"] = exporter.running
        // Changing playback files must not retarget an export already in flight.
        model.open(folder.appendingPathComponent("Another episode.mkv"))
        checks["changingFilesClearsMarkers"] = model.clipStart == nil && model.clipEnd == nil && !model.showClipExport
        checks["exportKeepsOriginalSource"] = exporter.source?.media == media
        for _ in 0..<100 { if !exporter.running { break }; await settle() }
        checks["separateFilesComplete"] = !exporter.running && exporter.error == nil && exporter.outputs.count == 3
            && exporter.outputs.allSatisfy { FileManager.default.fileExists(atPath: $0.path) }
        checks["separateExtensions"] = Set(exporter.outputs.map(\.pathExtension)) == ["mp4", "m4a", "srt"]
        if let subtitle = exporter.outputs.first(where: { $0.pathExtension == "srt" }),
           let contents = try? String(contentsOf: subtitle, encoding: .utf8) {
            let cues = Subtitles.parse(contents)
            checks["subtitleFileIsClippedAndRetimed"] = cues.count == 1 && abs((cues.first?.start ?? -1) - 0.5) < 0.1
                && abs((cues.first?.end ?? -1) - 3.5) < 0.1
        } else { checks["subtitleFileIsClippedAndRetimed"] = false }
        checks["completedProgress"] = exporter.progress == 1
        checks["sourceStillExists"] = FileManager.default.fileExists(atPath: media.path)
        checks["noVisibleWindows"] = !NSApp.windows.contains(where: \.isVisible)
        finish(checks)
    }
}
