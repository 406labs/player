import SwiftUI
import PlayerPresentation

@MainActor
func sharedSliderChecks() async -> [String: Bool] {
    var value = 60.0
    let binding = Binding(get: { value }, set: { value = $0 })
    let host = NSHostingView(rootView: PlayerSlider(value: binding, range: 48...140, step: 4, accent: .red, label: "Controller height"))
    let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 220, height: 24), styleMask: .borderless, backing: .buffered, defer: false)
    window.isReleasedWhenClosed = false; window.contentView = host
    defer { window.close() }
    try? await Task.sleep(nanoseconds: 200_000_000)
    host.layoutSubtreeIfNeeded()
    func find(_ view: NSView) -> PlayerNativeSlider? {
        if let slider = view as? PlayerNativeSlider { return slider }
        return view.subviews.compactMap(find).first
    }
    guard let slider = find(host) else { return ["sharedSliderHosted": false] }
    var checks: [String: Bool] = [:]
    slider.doubleValue = 63; slider.changed()
    checks["settingsSliderSnapsToStep"] = value == 64 && slider.doubleValue == 64
    let right = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: [], timestamp: 0,
                                windowNumber: window.windowNumber, context: nil, characters: "\u{F703}",
                                charactersIgnoringModifiers: "\u{F703}", isARepeat: false, keyCode: 124)!
    slider.keyDown(with: right)
    checks["settingsSliderKeyboardAdvancesOneStep"] = value == 68
    checks["settingsSliderAccessibilityDecrementsOneStep"] = slider.accessibilityPerformDecrement() && value == 64
    slider.doubleValue = 140; slider.changed(); slider.keyDown(with: right)
    checks["settingsSliderClampsToMaximum"] = value == 140
    slider.doubleValue = 48; slider.changed(); _ = slider.accessibilityPerformDecrement()
    checks["settingsSliderClampsToMinimum"] = value == 48
    slider.isEnabled = false
    slider.keyDown(with: right)
    checks["disabledSliderIgnoresInput"] = !slider.accessibilityPerformIncrement() && value == 48
    slider.isEnabled = true; slider.minValue = 0; slider.maxValue = 1; slider.step = nil
    slider.doubleValue = 0.375; slider.changed()
    checks["continuousSliderKeepsFractionalValues"] = value == 0.375
    checks["settingsSlidersSharePlaybackRenderer"] = slider.cell is PlayerSliderCell
    checks["sharedSliderTestStaysHeadless"] = !window.isVisible
    return checks
}

@MainActor
func controllerPreferenceChecks() -> [String: Bool] {
    let name = SmokeDefaults.suite("controller-test.\(UUID().uuidString)")
    let defaults = UserDefaults(suiteName: name)!
    defer { defaults.removePersistentDomain(forName: name) }
    defaults.set(["height": 72.0, "previousNext": false], forKey: "appearancePreferences")
    let preferences = PlayerPreferences(defaults: defaults)
    var checks = ["controllerUpgradeKeepsExistingLayout": preferences.controllerHeight == 72 && !preferences.previousNext && preferences.controllerOptions == .init()]
    preferences.controllerOptions.arrangement = .timelineAbove
    preferences.controllerOptions.size = .large
    preferences.controllerOptions.spacing = 6
    preferences.controllerOptions.progressHeight = 12
    preferences.controllerOptions.timeDisplay = .remaining
    preferences.controllerOptions.showEpisodesButton = false
    preferences.controllerOptions.visibleButtons = [.volume, .fullscreen]
    let restored = PlayerPreferences(defaults: defaults)
    checks["controllerOptionsPersist"] = restored.controllerOptions == preferences.controllerOptions
    checks["episodesButtonVisibilityPersists"] = !restored.controllerOptions.showEpisodesButton
    checks["controllerHeightFitsTwoRows"] = restored.displayedControllerHeight >= 86
    restored.resetTheme()
    checks["themeResetKeepsControllerOptions"] = restored.controllerOptions == preferences.controllerOptions
    restored.resetController()
    let reset = PlayerPreferences(defaults: defaults)
    checks["controllerResetRestoresAllDefaults"] = reset.controllerHeight == 48 && reset.previousNext && reset.controllerOptions == .init()
    reset.controllerOptions.size = .small
    reset.controllerHeight = reset.minimumControllerHeight
    let compact = PlayerPreferences(defaults: defaults)
    checks["compactControllerMinimumSurvivesReload"] = reset.displayedControllerHeight == 48 && compact.displayedControllerHeight == reset.displayedControllerHeight
    var options = ControllerLayoutOptions()
    options.size = .large; options.spacing = 8
    let narrow = options.plan(width: 480, height: 48, previousNext: true)
    let wide = options.plan(width: 1120, height: 48, previousNext: true)
    checks["narrowRailUsesOverflowAndTwoRows"] = narrow.stacked && narrow.overflow && narrow.height >= 86
    checks["wideRailRetainsInlineLayout"] = !wide.stacked && !wide.overflow
    options.visibleButtons = []
    let withEpisodes = options.plan(width: 240, height: 48, previousNext: false)
    options.showEpisodesButton = false
    checks["episodesButtonCountsTowardLayout"] = withEpisodes.stacked && !options.plan(width: 240, height: 48, previousNext: false).stacked
    checks["hiddenButtonsFreeTimelineSpace"] = !options.plan(width: 480, height: 48, previousNext: false).stacked
    options.spacing = -10; options.progressHeight = 999
    defaults.set(try? JSONEncoder().encode(options), forKey: "controllerLayout")
    let invalid = PlayerPreferences(defaults: defaults)
    checks["controllerRangesAreClampedOnLoad"] = invalid.controllerOptions.spacing == 0 && invalid.controllerOptions.progressHeight == 16
    let legacy: [String: Any] = ["arrangement": "timelineAbove", "size": "large", "spacing": 6,
                                 "progressWidth": 55, "timeDisplay": "remaining", "visibleButtons": ["volume"]]
    defaults.set(try? JSONSerialization.data(withJSONObject: legacy), forKey: "controllerLayout")
    let migrated = PlayerPreferences(defaults: defaults).controllerOptions
    checks["existingLayoutsKeepEpisodesButtonVisible"] = migrated.showEpisodesButton
    checks["progressWidthMigrationPreservesOtherOptions"] = migrated.arrangement == .timelineAbove && migrated.size == .large
        && migrated.spacing == 6 && migrated.timeDisplay == .remaining && migrated.visibleButtons == [.volume] && migrated.progressHeight == 8
    return checks
}

@MainActor
func captureControllerLayouts(model: PlayerModel) async -> [String: Bool] {
    guard let window = NSApp.windows.first(where: { $0 is PlayerWindow }), let view = window.contentView else { return ["controllerPlayerWindowFound": false] }
    let preferences = PlayerPreferences.shared
    let originalSize = view.frame.size, originalPanel = model.showSubtitles
    let originalLayout = preferences.controllerOptions, originalHeight = preferences.controllerHeight, originalNavigation = preferences.previousNext
    let originalPosition = model.position, wasPaused = model.paused
    if !wasPaused { model.togglePause() }
    defer {
        preferences.controllerOptions = originalLayout; preferences.controllerHeight = originalHeight; preferences.previousNext = originalNavigation
        model.showSubtitles = originalPanel; window.setContentSize(originalSize)
        model.scrub(to: originalPosition)
        if !wasPaused { model.togglePause() }
    }
    func sliders(_ view: NSView) -> [TimelineSlider] {
        (view as? TimelineSlider).map { [$0] } ?? view.subviews.flatMap { sliders($0) }
    }
    func settle() async { try? await Task.sleep(nanoseconds: 300_000_000); view.layoutSubtreeIfNeeded() }
    var checks: [String: Bool] = [:]
    var fullWidth: CGFloat = 0
    for name in ["inline", "thin-progress", "thick-progress", "timeline-above", "narrow", "minimal"] {
        preferences.resetController()
        preferences.controllerOptions.timeDisplay = .hidden
        window.setContentSize(NSSize(width: name == "narrow" ? 800 : 1120, height: 640))
        model.showSubtitles = name == "narrow"
        if name == "thin-progress" { preferences.controllerOptions.progressHeight = 2 }
        if name == "thick-progress" { preferences.controllerOptions.progressHeight = 16 }
        if name == "timeline-above" {
            preferences.controllerOptions.arrangement = .timelineAbove
            preferences.controllerOptions.timeDisplay = .remaining
        }
        if name == "narrow" {
            preferences.controllerOptions.size = .large; preferences.controllerOptions.spacing = 8
        }
        if name == "minimal" {
            preferences.controllerOptions.visibleButtons = []; preferences.previousNext = false
            preferences.controllerOptions.showEpisodesButton = false
            preferences.controllerOptions.size = .small
        }
        await settle()
        guard let slider = sliders(view).first(where: { !$0.isHiddenOrHasHiddenAncestor && $0.bounds.width >= 48 }) else {
            checks["timelineVisible-\(name)"] = false; continue
        }
        let frame = slider.convert(slider.bounds, to: view)
        checks["timelineVisible-\(name)"] = view.bounds.contains(frame) && (name != "narrow" || frame.maxX <= 480)
        if name == "inline" { fullWidth = slider.bounds.width }
        if name == "thin-progress" { checks["progressHeightKeepsTimelineWidth"] = abs(slider.bounds.width - fullWidth) < 1 }
        let bar = (slider.cell as? NSSliderCell)?.barRect(flipped: slider.isFlipped)
        checks["progressHeightApplied-\(name)"] = bar?.height == CGFloat(preferences.controllerOptions.progressHeight)
        slider.doubleValue = 6; slider.changed()
        await settle()
        checks["scrubbingWorks-\(name)"] = abs(model.position - 6) < 0.5
        window.effectiveAppearance.performAsCurrentDrawingAppearance {
            if let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                view.cacheDisplay(in: view.bounds, to: bitmap)
                try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: "/tmp/player-controller-\(name).png"))
            }
        }
    }
    checks["controllerTestsStayHeadless"] = NSApp.windows.allSatisfy { !$0.isVisible }
    return checks
}
