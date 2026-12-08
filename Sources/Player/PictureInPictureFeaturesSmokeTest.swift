import AppKit

@MainActor
func pictureInPicturePlacementChecks() -> [String: Bool] {
    let screen = NSRect(x: -1440, y: 40, width: 1440, height: 860)
    let frame = NSRect(x: -1300, y: 180, width: 480, height: 270)
    let suite = SmokeDefaults.suite("pip-placement-test.\(UUID().uuidString)")
    let defaults = UserDefaults(suiteName: suite)!
    defer { defaults.removePersistentDomain(forName: suite) }
    let preferences = PlayerPreferences(defaults: defaults)
    preferences.pictureInPicturePlacement = PictureInPicturePlacement(frame: frame, screen: screen, displayID: 7)
    let loaded = PlayerPreferences(defaults: defaults).pictureInPicturePlacement
    var checks: [String: Bool] = [:]
    let restored = loaded?.frame(on: screen, ratio: 16 / 9, minimum: 280, maximum: 900)
    checks["piPPlacementPersistsAcrossInstances"] = restored == frame && loaded?.displayID == 7
    let smaller = NSRect(x: 0, y: 0, width: 640, height: 480)
    let adapted = loaded?.frame(on: smaller, ratio: 9 / 16, minimum: 240, maximum: 270)
    checks["piPPlacementFitsChangedDisplayAndAspect"] = adapted.map { smaller.contains($0) && abs($0.width / $0.height - 9 / 16) < 0.001 } ?? false
    for (name, x, y) in [("bottomLeft", screen.minX + 20, screen.minY + 20),
                         ("bottomRight", screen.maxX - frame.width - 20, screen.minY + 20),
                         ("topLeft", screen.minX + 20, screen.maxY - frame.height - 20),
                         ("topRight", screen.maxX - frame.width - 20, screen.maxY - frame.height - 20)] {
        let near = NSRect(x: x + 15, y: y - 15, width: frame.width, height: frame.height)
        let snapped = PictureInPicturePlacement.snapped(near, to: screen)
        checks["piPSnaps-\(name)"] = snapped.origin == NSPoint(x: x, y: y) && snapped.size == frame.size
    }
    checks["piPLeavesFreePlacementAlone"] = PictureInPicturePlacement.snapped(frame, to: screen) == frame
    defaults.set(Data("invalid".utf8), forKey: "pictureInPicturePlacement")
    checks["piPIgnoresInvalidPlacement"] = preferences.pictureInPicturePlacement == nil
    return checks
}

@MainActor
func pictureInPictureControlsChecks(panel: NSPanel, model: PlayerModel) async -> [String: Bool] {
    guard let content = panel.contentView else { return ["piPControlsContentAvailable": false] }
    let savedFrame = panel.frame, savedPosition = model.position, savedVolume = model.volume
    let wasPaused = model.paused
    defer {
        if model.isSeeking { model.setScrubbing(false) }
        model.volume = savedVolume; model.seek(savedPosition, showFeedback: false)
        if model.paused != wasPaused { model.togglePause() }
        panel.setFrame(savedFrame, display: true)
    }
    func settle() async { try? await Task.sleep(nanoseconds: 250_000_000); content.layoutSubtreeIfNeeded() }
    func sliders(_ view: NSView) -> [NSSlider] {
        (view as? NSSlider).map { [$0] } ?? view.subviews.flatMap(sliders)
    }
    let hover = NSEvent.mouseEvent(with: .mouseMoved, location: .zero, modifierFlags: [],
                                  timestamp: 0, windowNumber: panel.windowNumber, context: nil,
                                  eventNumber: 0, clickCount: 0, pressure: 0)!
    content.mouseEntered(with: hover); await settle()
    guard let timeline = sliders(content).compactMap({ $0 as? TimelineSlider }).first,
          let volume = sliders(content).compactMap({ $0 as? PlayerNativeSlider }).first else {
        return ["piPTimelineAndVolumeAvailable": false]
    }
    var checks: [String: Bool] = [:]
    let savedSubtitlePosition = PlayerPreferences.shared.subtitlePosition
    checks["piPHoverRaisesSubtitles"] = (model.engine.number("sub-pos") ?? 100) < savedSubtitlePosition
    let raisedSubtitlePosition = model.engine.number("sub-pos") ?? 100
    content.mouseExited(with: hover)
    if !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion {
        try? await Task.sleep(nanoseconds: 80_000_000)
        let opacity = content.subviews.dropFirst().first?.alphaValue ?? 0
        checks["piPHUDAndSubtitlesTweenTogether"] = opacity > 0 && opacity < 1
            && (model.engine.number("sub-pos") ?? 100) > raisedSubtitlePosition
            && (model.engine.number("sub-pos") ?? 100) < savedSubtitlePosition
    }
    await settle()
    checks["piPHideRestoresSubtitlePosition"] = model.engine.number("sub-pos") == savedSubtitlePosition
    content.mouseEntered(with: hover)
    for (name, width) in [("default", savedFrame.width), ("minimum", panel.contentMinSize.width)] {
        panel.setContentSize(NSSize(width: width, height: width / panel.contentAspectRatio.width)); await settle()
        let subtitlePosition = model.engine.number("sub-pos") ?? 100
        checks["piPSubtitlesClearResizedHUD-\(name)"] = (1 - subtitlePosition / 100) * content.bounds.height >= 79.9
        for (kind, control) in [("timeline", timeline as NSSlider), ("volume", volume as NSSlider)] {
            let rect = control.convert(control.bounds, to: content)
            checks["piPControlFits-\(name)-\(kind)"] = content.bounds.contains(rect) && rect.width >= 30
            let target = content.hitTest(content.convert(NSPoint(x: rect.midX, y: rect.midY), to: content.superview))
            checks["piPControlReceivesClicks-\(name)-\(kind)"] = target === control || target?.isDescendant(of: control) == true
        }
    }
    panel.setFrame(savedFrame, display: true); await settle()
    if model.paused { model.togglePause() }
    timeline.onEditingChanged?(true)
    timeline.doubleValue = 6; timeline.changed(); await settle()
    checks["piPScrubbingPausesAndSeeks"] = model.paused && model.isSeeking && abs(model.position - 6) < 0.2
    content.mouseExited(with: hover)
    checks["piPControlsStayVisibleDuringScrub"] = !timeline.isHiddenOrHasHiddenAncestor && timeline.superview?.alphaValue != 0
    checks["piPSubtitlesStayRaisedDuringScrub"] = (model.engine.number("sub-pos") ?? 100) < savedSubtitlePosition
    timeline.onEditingChanged?(false); await settle()
    checks["piPScrubbingResumesPlayback"] = !model.paused && !model.isSeeking
    // Playback resumption can occupy the main run loop; allow the final tween
    // tick to arrive without assuming an exact wall-clock scheduling deadline.
    for _ in 0..<5 where model.engine.number("sub-pos") != savedSubtitlePosition {
        try? await Task.sleep(nanoseconds: 50_000_000)
    }
    checks["piPEndingScrubOutsideRestoresSubtitles"] = model.engine.number("sub-pos") == savedSubtitlePosition
    if !checks["piPEndingScrubOutsideRestoresSubtitles"]! {
        print("PiP fade after scrub: position=\(model.engine.number("sub-pos") ?? -1), opacity=\(content.subviews.dropFirst().first?.alphaValue ?? -1)")
    }
    model.togglePause()
    content.mouseEntered(with: hover)
    timeline.onEditingChanged?(true); timeline.doubleValue = 8; timeline.changed()
    timeline.onEditingChanged?(false); await settle()
    checks["piPScrubbingPreservesPause"] = model.paused && abs(model.position - 8) < 0.2
    volume.doubleValue = 37; volume.changed(); await settle()
    checks["piPVolumeChangesPlayback"] = abs(model.volume - 37) < 0.1 && abs((model.engine.number("volume") ?? 0) - 37) < 0.1
    model.toggleMute(); await settle()
    checks["piPMuteUpdatesVolumeControl"] = model.volume == 0 && volume.doubleValue == 0
    model.toggleMute(); await settle()
    checks["piPUnmuteRestoresVolume"] = model.volume == 37 && volume.doubleValue == 37
    let preferences = PlayerPreferences.shared
    let savedAppearance = preferences.appearance, savedAccents = preferences.accentOverrides
    defer { preferences.appearance = savedAppearance; preferences.accentOverrides = savedAccents }
    for mode in ["Dark", "Light"] {
        preferences.appearance = mode
        preferences.accentHex = mode == "Dark" ? "D6B58C" : "7954A2"
        await settle()
        let expected = NSColor(preferences.accentColor).usingColorSpace(.deviceRGB)
        checks["piPNativeAppearanceFollowsTheme-\(mode)"] = panel.effectiveAppearance.bestMatch(from: [.aqua, .darkAqua])
            == (mode == "Light" ? .aqua : .darkAqua)
        checks["piPThemeUpdatesBothSliders-\(mode)"] = [timeline as NSSlider, volume as NSSlider].allSatisfy {
            guard let cell = $0.cell as? PlayerSliderCell else { return false }
            return cell.accent.usingColorSpace(.deviceRGB) == expected
        }
        if let directory = ProcessInfo.processInfo.environment["PLAYER_UI_SCREENSHOT_DIR"] {
            // Force hover chrome only in this hidden snapshot; do not move the real pointer.
            content.mouseEntered(with: hover)
            content.subviews.filter { !($0 is VideoView) }.forEach { $0.alphaValue = 1 }
            content.layoutSubtreeIfNeeded()
            if let bitmap = content.bitmapImageRepForCachingDisplay(in: content.bounds) {
                content.cacheDisplay(in: content.bounds, to: bitmap)
                try? FileManager.default.createDirectory(atPath: directory, withIntermediateDirectories: true)
                try? bitmap.representation(using: .png, properties: [:])?.write(
                    to: URL(fileURLWithPath: directory).appendingPathComponent("pip-theme-\(mode.lowercased()).png"))
            }
        }
    }
    return checks
}
