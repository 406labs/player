import Foundation
import SwiftUI
import PlayerPresentation

@MainActor
func captureAppearanceTransitions(model: PlayerModel) async -> [String: Bool] {
    var checks: [String: Bool] = [:]
    let preferences = PlayerPreferences.shared
    var rose = preferences.draftTheme()
    rose.name = "Test Rose"
    rose.light = .init(accent: "D80033", background: "FFF4F7")
    rose.dark = .init(accent: "FF0000", background: "0F0F11")
    preferences.saveTheme(rose)
    let window = SettingsWindow(contentRect: NSRect(origin: .zero, size: PreferencesView.windowSize),
        styleMask: [.titled, .closable], backing: .buffered, defer: false)
    window.isReleasedWhenClosed = false
    window.appearance = preferences.nativeAppearance
    window.contentView = NSHostingView(rootView: PreferencesView(page: .appearance, tabFocus: window.tabFocus))
    defer { window.close(); preferences.deleteTheme(id: rose.id); preferences.reset() }
    checks["settingsOpensWithoutTabFocusRing"] = !window.tabFocus.showsKeyboardFocus
    let now = ProcessInfo.processInfo.systemUptime
    if let tab = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: [], timestamp: now,
                                  windowNumber: window.windowNumber, context: nil, characters: "\t",
                                  charactersIgnoringModifiers: "\t", isARepeat: false, keyCode: 48),
       let click = NSEvent.mouseEvent(with: .leftMouseDown, location: NSPoint(x: 5, y: 5), modifierFlags: [],
                                      timestamp: now, windowNumber: window.windowNumber, context: nil,
                                      eventNumber: 0, clickCount: 1, pressure: 1) {
        window.sendEvent(tab)
        checks["tabNavigationShowsFocusRing"] = window.tabFocus.showsKeyboardFocus
        window.sendEvent(click)
        checks["clickingSettingsClearsTabFocusRing"] = !window.tabFocus.showsKeyboardFocus
    }
    func capture(_ name: String) -> Bool {
        guard let view = window.contentView else { return false }
        view.layoutSubtreeIfNeeded()
        var captured = false
        window.effectiveAppearance.performAsCurrentDrawingAppearance {
            if let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                view.cacheDisplay(in: view.bounds, to: bitmap)
                if let data = bitmap.representation(using: .png, properties: [:]) {
                    do { try data.write(to: URL(fileURLWithPath: "/tmp/player-theme-\(name).png")); captured = true }
                    catch { captured = false }
                }
            }
        }
        return captured
    }
    for (name, theme, mode) in [("builtin-dark", "Graphite", "Dark"), ("builtin-light", "Graphite", "Light"),
                                ("custom-dark", rose.id, "Dark"), ("custom-light", rose.id, "Light"),
                                ("back-to-dark", "Graphite", "Dark")] {
        preferences.skin = theme; preferences.appearance = mode
        try? await Task.sleep(nanoseconds: 200_000_000)
        checks["themeAppearance-\(name)"] = window.effectiveAppearance.bestMatch(from: [.aqua, .darkAqua]) == (mode == "Light" ? .aqua : .darkAqua)
        checks["themeCapture-\(name)"] = capture(name)
    }
    preferences.controllerHeight = 140; preferences.previousNext = false
    for mode in ["Light", "Dark"] {
        preferences.skin = rose.id; preferences.appearance = mode
        window.setContentSize(PreferencesView.windowSize)
        window.contentView = NSHostingView(rootView: PreferencesView(page: .finder))
        try? await Task.sleep(nanoseconds: 200_000_000)
        checks["finderAccentCapture-\(mode)"] = capture("finder-accent-\(mode.lowercased())")
        let current = URL(fileURLWithPath: "/tmp/Episode 1.mkv")
        let next = URL(fileURLWithPath: "/tmp/Episode 2.mkv")
        window.setContentSize(NSSize(width: 448, height: 240))
        window.contentView = NSHostingView(rootView: NextFilePromptView(model: model, prompt: .init(current: current, next: next))
            .background(preferences.surface).environment(\.controlActiveState, .key))
        try? await Task.sleep(nanoseconds: 200_000_000)
        checks["nextFileAccentCapture-\(mode)"] = capture("next-file-accent-\(mode.lowercased())")
    }
    window.setContentSize(PreferencesView.windowSize)
    window.contentView = NSHostingView(rootView: PreferencesView(page: .controller))
    try? await Task.sleep(nanoseconds: 200_000_000)
    checks["tallControllerCapture"] = capture("controller-tall")
    preferences.controllerHeight = 48; preferences.previousNext = true
    preferences.controllerOptions.arrangement = .timelineAbove
    preferences.controllerOptions.size = .large
    preferences.controllerOptions.spacing = 6
    preferences.controllerOptions.progressHeight = 12
    preferences.controllerOptions.timeDisplay = .remaining
    try? await Task.sleep(nanoseconds: 200_000_000)
    checks["controllerOptionsCapture"] = capture("controller-options")
    preferences.resetController()
    for mode in ["Light", "Dark"] {
        window.contentView = NSHostingView(rootView: ThemeEditor(theme: rose, mode: mode, preferences: preferences))
        window.setContentSize(NSSize(width: 700, height: 460))
        try? await Task.sleep(nanoseconds: 200_000_000)
        checks["themeEditorCapture-\(mode)"] = capture("editor-\(mode.lowercased())")
    }
    // Exercise the same KVO path as a system change without changing macOS settings.
    let originalAppearance = NSApp.appearance
    preferences.skin = rose.id; preferences.appearance = "System"
    NSApp.appearance = NSAppearance(named: .aqua)
    try? await Task.sleep(nanoseconds: 200_000_000)
    checks["systemLightObservation"] = preferences.resolvedMode == "Light" && preferences.accentHex == rose.light.accent
    NSApp.appearance = NSAppearance(named: .darkAqua)
    try? await Task.sleep(nanoseconds: 200_000_000)
    checks["systemDarkObservation"] = preferences.resolvedMode == "Dark" && preferences.accentHex == rose.dark.accent
    NSApp.appearance = originalAppearance
    checks["appearanceTransitionsStayHeadless"] = !window.isVisible
    return checks
}

@MainActor
func skinPreferenceChecks() -> [String: Bool] {
    let suite = SmokeDefaults.suite("theme-test.\(UUID().uuidString)")
    let defaults = UserDefaults(suiteName: suite)!
    defer { defaults.removePersistentDomain(forName: suite) }
    let preferences = PlayerPreferences(defaults: defaults)
    var checks: [String: Bool] = [:]
    for theme in PlayerTheme.builtIns {
        preferences.skin = theme.id
        for mode in ["Light", "Dark"] {
            preferences.appearance = mode
            checks["builtInPalette-\(theme.id)-\(mode)"] = preferences.currentPalette == theme.palette(for: mode)
        }
    }
    let selectedBefore = preferences.selectedTheme
    let storedBefore = defaults.dictionary(forKey: "appearancePreferences")! as NSDictionary
    var draft = preferences.draftTheme()
    draft.name = "Rose"
    draft.light = .init(accent: "DD0033", background: "FFF3F8")
    draft.dark = .init(accent: "FF6688", background: "23191F")
    checks["draftDoesNotChangeAppOrStorage"] = preferences.selectedTheme == selectedBefore && preferences.customThemes.isEmpty
        && storedBefore == defaults.dictionary(forKey: "appearancePreferences")! as NSDictionary
    preferences.appearance = "Light"
    checks["themeSaves"] = preferences.saveTheme(draft)
    preferences.appearance = "Dark"
    checks["modeKeepsThemeAndChangesPalette"] = preferences.skin == draft.id && preferences.currentPalette == draft.dark
    preferences.skin = "Mineral"; preferences.skin = draft.id
    checks["themeSelectionKeepsMode"] = preferences.appearance == "Dark" && preferences.currentPalette == draft.dark
    preferences.appearance = "Light"
    let restored = PlayerPreferences(defaults: defaults)
    checks["bothPalettesAndModePersist"] = restored.selectedTheme == draft && restored.appearance == "Light" && restored.currentPalette == draft.light
    var edited = restored.draftTheme()
    edited.name = "Rose Garden"; edited.dark.accent = "F5A664"
    checks["editingDoesNotMutateSavedTheme"] = restored.selectedTheme == draft
    checks["updateKeepsOtherPalette"] = restored.saveTheme(edited) && restored.customThemes.count == 1
        && restored.selectedTheme.light == draft.light && PlayerPreferences(defaults: defaults).selectedTheme == edited
    var duplicate = restored.draftTheme(copy: true)
    duplicate.name = "rose garden"
    checks["duplicateAndEmptyNamesRejected"] = !restored.saveTheme(duplicate) && restored.themeNameError("  ") != nil
    duplicate.name = "Rose Copy"
    checks["duplicateHasIndependentIdentity"] = restored.saveTheme(duplicate) && duplicate.id != edited.id && restored.customThemes.count == 2
    restored.appearance = "System"; restored.updateSystemAppearance(false)
    checks["systemUsesLightPalette"] = restored.currentPalette == duplicate.light
    restored.updateSystemAppearance(true)
    checks["systemUsesDarkPalette"] = restored.currentPalette == duplicate.dark && restored.skin == duplicate.id
    restored.appearance = "Light"; restored.updateSystemAppearance(true)
    checks["explicitModeIgnoresSystem"] = restored.currentPalette == duplicate.light
    restored.reset()
    checks["resetPreservesThemes"] = restored.customThemes.count == 2 && restored.skin == "Mineral"
    restored.skin = duplicate.id; restored.deleteTheme(id: duplicate.id)
    checks["deleteOnlySelectedTheme"] = restored.skin == "Mineral" && restored.customThemes.map(\.id) == [edited.id]

    defaults.removePersistentDomain(forName: suite)
    let legacyData = Data(#"[{"id":"custom:legacy","name":"YouTube Dark","accent":"FF0033","background":"101010","appearance":"Dark"}]"#.utf8)
    defaults.set(legacyData, forKey: "customSkins")
    defaults.set(["skin": "custom:legacy", "appearance": "Dark", "accent": "FF0033", "paletteVersion": 2,
                  "height": 96.0, "previousNext": false], forKey: "appearancePreferences")
    let legacy = PlayerPreferences(defaults: defaults)
    checks["legacyPaletteAndLayoutPreserved"] = legacy.skin == "custom:legacy" && legacy.currentPalette == .init(accent: "FF0033", background: "101010")
        && legacy.controllerHeight == 96 && !legacy.previousNext && legacy.customThemes.count == 1
    checks["legacyOriginalStorageKept"] = defaults.data(forKey: "customSkins") == legacyData
    legacy.appearance = "Light"
    checks["legacyGetsLightCounterpart"] = !legacy.currentPalette.isDark && legacy.accentHex == "FF0033"
    let again = PlayerPreferences(defaults: defaults)
    checks["migrationIsIdempotent"] = again.customThemes == legacy.customThemes && again.appearance == "Light"

    defaults.removePersistentDomain(forName: suite)
    defaults.set(["skin": "Graphite", "appearance": "Light", "accent": "337799", "paletteVersion": 2,
                  "backgrounds": ["Light": "F1F2F3", "Dark": "102030"]], forKey: "appearancePreferences")
    let unsaved = PlayerPreferences(defaults: defaults)
    checks["legacyUnsavedColorsBecomeTheme"] = !unsaved.selectedTheme.isBuiltIn && unsaved.currentPalette == .init(accent: "337799", background: "F1F2F3")
        && unsaved.selectedTheme.dark == .init(accent: "337799", background: "102030")
    for (hex, expected) in [("FF0000", "FFFFFF"), ("FF0033", "FFFFFF"), ("0000FF", "FFFFFF"),
                             ("000000", "FFFFFF"), ("FFFFFF", "000000"), ("FFFF00", "000000"),
                             ("00FF00", "000000"), ("B9A7E8", "000000")] {
        let palette = ThemePalette(accent: hex, background: "0F0F11")
        checks["accentLabel-\(hex)"] = ThemePalette.hex(palette.accentForeground) == expected
    }
    // Read the actual foreground returned by the palette, not a duplicate selection formula.
    for hex in ["000000", "FFFFFF", "777777", "FF0000", "B9A7E8"] {
        let palette = ThemePalette(accent: "FF0000", background: hex)
        let foreground = ThemePalette.luminance(ThemePalette.hex(palette.foreground)!)
        let background = ThemePalette.luminance(hex)
        let contrast = (max(foreground, background) + 0.05) / (min(foreground, background) + 0.05)
        checks["readableForeground-\(hex)"] = contrast >= 4.5
    }
    return checks
}
