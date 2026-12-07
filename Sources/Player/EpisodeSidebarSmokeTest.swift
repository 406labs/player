import AppKit
import PlayerCore
import PlayerPresentation

@MainActor
func runEpisodeSidebarSmokeTest(model: PlayerModel, window: NSWindow) {
    Task { @MainActor in
        func settle(_ seconds: Double = 0.3) async { try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000)) }
        func loaded() async { for _ in 0..<40 { if model.loaded && !model.episodesLoading { break }; await settle(0.1) }; await settle() }
        func viewport(_ view: NSView?) -> VideoContainer? {
            guard let view else { return nil }
            return view as? VideoContainer ?? view.subviews.compactMap { viewport($0) }.first
        }
        model.volume = 0; model.mpv.validateFrames = true
        await loaded()
        guard let original = model.media else { NSApp.terminate(nil); return }
        model.mpv.set("pause", "yes"); model.paused = true
        let folder = original.deletingLastPathComponent()
        let first = folder.appendingPathComponent("Episode 1.mkv"), last = folder.appendingPathComponent("Episode 10.mkv")
        var record = PlaybackRecord(); record.duration = 24; record.position = 24
        try? RecordStore().save(record, for: first)
        record.position = 8; try? RecordStore().save(record, for: last)
        let viewMenu = NSApp.mainMenu?.items.first(where: { $0.title == "View" })?.submenu
        let item = viewMenu?.items.first(where: { $0.title == "Episodes" })
        var checks = ["shortcutRegistered": item?.keyEquivalent == "e" && item?.keyEquivalentModifierMask == [.command]]
        if let item, let action = item.action { NSApp.sendAction(action, to: item.target, from: item) }
        await loaded()
        checks["shortcutOpensSidebar"] = model.showEpisodes && model.episodePanelVisibility.progress == 1
        checks["naturalEpisodeOrder"] = model.episodes(matching: "").map(\.lastPathComponent) == ["Episode 1.mkv", "Episode 2.mkv", "Episode 10.mkv"]
        checks["loadsWatchedStateBeyondHistory"] = model.episodeRecords[first]?.position == 24
        checks["loadsResumeProgress"] = model.episodeRecords[last]?.position == 8
        checks["searchFindsEpisode"] = model.episodes(matching: "10") == [last]
        checks["emptySearchResults"] = model.episodes(matching: "missing episode").isEmpty
        let session = model.mediaSession
        model.seek(6, showFeedback: false); await settle()
        model.openEpisode(original); await settle()
        checks["currentRowDoesNotRestartPlayback"] = model.mediaSession == session && abs(model.position - 6) < 0.2
        model.openEpisode(last); await loaded()
        checks["clickResumesSelectedEpisode"] = model.media == last && model.mpv.path == last.path && model.position >= 7.9 && model.position < 11
        checks["staysOpenAcrossEpisodes"] = model.showEpisodes && model.folderQueue?.currentIndex == 2
        checks["outgoingProgressSaved"] = abs(RecordStore().load(for: original).position - 6) < 0.2
        model.openEpisode(first); await loaded()
        checks["watchedEpisodeReplaysFromStart"] = model.position < 3 && model.media == first
        model.navigateFolder(1); await loaded()
        checks["nextPreviousNavigationUpdatesSidebar"] = model.media == original && model.folderQueue?.currentIndex == 1 && model.showEpisodes
        model.mpv.set("pause", "yes"); model.paused = true
        let added = folder.appendingPathComponent("Episode 3.mkv")
        try? FileManager.default.copyItem(at: original, to: added)
        model.refreshEpisodes(); await loaded()
        checks["refreshIncludesNewEpisode"] = model.episodes(matching: "3") == [added]
        try? FileManager.default.removeItem(at: added)
        model.refreshEpisodes(); await loaded()
        checks["refreshRemovesDeletedEpisode"] = !model.episodes(matching: "").contains(added)
        model.showSubtitles = true; await settle()
        checks["sidebarsShareAvailableSpace"] = !model.showEpisodes && model.showSubtitles
        model.showEpisodes = true; await loaded()
        checks["episodeSidebarClosesSubtitleSidebar"] = model.showEpisodes && !model.showSubtitles
        if let viewport = viewport(window.contentView) {
            var smooth = true, stable = true, windowStable = true
            for fullscreen in [false, true] {
                model.isFullscreen = fullscreen; await settle()
                for visible in [false, true] {
                    let size = window.frame.size, backing = viewport.video.bounds.size, initialWidth = viewport.bounds.width
                    var widths: [CGFloat] = []
                    viewport.onViewportChanged = { newSize in
                        widths.append(newSize.width)
                        if viewport.animatingResize { stable = stable && viewport.video.bounds.size == backing }
                    }
                    if let item, let action = item.action { NSApp.sendAction(action, to: item.target, from: item) }
                    await settle(0.35)
                    let finalWidth = viewport.bounds.width
                    let intermediate = Set(widths.filter { $0 > min(initialWidth, finalWidth) + 1 && $0 < max(initialWidth, finalWidth) - 1 })
                    smooth = smooth && model.showEpisodes == visible && abs(finalWidth - initialWidth) > 200
                        && (NSWorkspace.shared.accessibilityDisplayShouldReduceMotion || intermediate.count >= 3)
                    windowStable = windowStable && size == window.frame.size
                }
            }
            viewport.onViewportChanged = nil
            checks["smoothToggleInWindowAndFullscreen"] = smooth
            checks["videoBackingStableWhileAnimating"] = stable
            checks["windowSizeUnchangedByToggle"] = windowStable
        } else { checks["videoViewportExists"] = false }
        model.isFullscreen = false; await settle()
        window.setContentSize(NSSize(width: 800, height: 540)); await settle()
        checks["sidebarFitsMinimumWindow"] = (window.contentView?.fittingSize.width ?? 0) <= 801
            && (window.contentView?.fittingSize.height ?? 0) <= 541
        let frames = model.mpv.renderedFrames
        model.togglePause(); await settle(); model.togglePause()
        checks["videoRendersWithSidebar"] = model.mpv.renderedFrames > frames
        window.setContentSize(NSSize(width: 1120, height: 740)); await settle()
        if let path = ProcessInfo.processInfo.environment["PLAYER_EPISODE_PREVIEW"], let host = window.contentView,
           let bitmap = host.bitmapImageRepForCachingDisplay(in: host.bounds) {
            host.cacheDisplay(in: host.bounds, to: bitmap)
            try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
        }
        model.showHistory(); await settle()
        checks["historyClosesAndClearsSidebar"] = !model.showEpisodes && model.episodeRecords.isEmpty && model.folderQueue == nil
        checks["noVisibleWindows"] = !NSApp.windows.contains(where: \.isVisible)
        if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
           let data = try? JSONSerialization.data(withJSONObject: ["episodeSidebarChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
            try? data.write(to: URL(fileURLWithPath: path))
        }
        NSApp.terminate(nil)
    }
}
