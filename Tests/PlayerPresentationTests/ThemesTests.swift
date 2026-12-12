import Foundation
import Testing
@testable import PlayerPresentation

/// Settings live as files in a folder each test deletes, as in `PlaybackPreferencesTests`.
final class ThemesTests {
    private let folder = FileManager.default.temporaryDirectory
        .appendingPathComponent("player-themes-\(UUID().uuidString)", isDirectory: true)

    init() throws { try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true) }

    deinit { try? FileManager.default.removeItem(at: folder) }

    private func suite() -> UserDefaults {
        UserDefaults(suiteName: folder.appendingPathComponent(UUID().uuidString).path)!
    }

    // MARK: - Palettes

    @Test func builtInsUseTheMacOSColors() {
        let themes = PlayerTheme.builtIns
        #expect(themes.map(\.id) == ["Mineral", "Graphite", "Paper"])
        #expect(themes.map(\.name) == ["Mineral", "Graphite", "Paper"])
        #expect(themes[0].light == ThemePalette(accent: "34778C", background: "E9EEF0"))
        #expect(themes[0].dark == ThemePalette(accent: "A8D4E0", background: "152126"))
        #expect(themes[1].light == ThemePalette(accent: "70549F", background: "F0F1F3"))
        #expect(themes[1].dark == ThemePalette(accent: "B9A7E8", background: "17191C"))
        #expect(themes[2].light == ThemePalette(accent: "956329", background: "EEECE7"))
        #expect(themes[2].dark == ThemePalette(accent: "DDA76B", background: "25231F"))
        #expect(themes.allSatisfy { $0.isBuiltIn })
    }

    @Test func builtInPalettesChooseTheMacOSContrast() {
        for theme in PlayerTheme.builtIns {
            // Light palettes: black text on the background, white labels on the darker accent.
            #expect(!theme.light.isDark, "\(theme.name) light")
            #expect(theme.light.foreground == .black)
            #expect(theme.light.accentForeground == .white, "\(theme.name) light accent")
            // Dark palettes: white text, black labels on the pale accent.
            #expect(theme.dark.isDark, "\(theme.name) dark")
            #expect(theme.dark.foreground == .white)
            #expect(theme.dark.accentForeground == .black, "\(theme.name) dark accent")
        }
    }

    @Test func strongAccentFillsKeepWhiteLabels() {
        let red = ThemePalette(accent: "FF0000", background: "FFFFFF")
        // Black would contrast more with pure red, but the accent rule favors white at 3:1 or better.
        #expect(red.accentForeground == .white)
        #expect(!ThemePalette.usesLightForeground(on: "FF0000"))
        #expect(ThemePalette(accent: "FFFF00", background: "000000").accentForeground == .black)
    }

    @Test func derivedColorsFollowTheForeground() {
        let dark = PlayerTheme.builtIns[0].dark, light = PlayerTheme.builtIns[0].light
        #expect(dark.secondary == ThemeRGBA.white.opacity(0.65))
        #expect(dark.control == ThemeRGBA.white.opacity(0.08))
        #expect(light.control == ThemeRGBA.black.opacity(0.045))
        #expect(light.border == ThemeRGBA.black.opacity(0.16))
    }

    @Test func hexValidation() {
        #expect(ThemePalette.isHex("A8D4E0"))
        #expect(ThemePalette.isHex("a8d4e0"))
        #expect(!ThemePalette.isHex("A8D4E"))
        #expect(!ThemePalette.isHex("A8D4EG"))
        #expect(!ThemePalette.isHex("#A8D4E"))
        #expect(!ThemePalette(accent: "A8D4E0", background: "nope").isValid)
    }

    @Test func counterpartKeepsTheHueAndSetsTheBrightness() {
        let mineral = PlayerTheme.builtIns[0]
        // Reference values from Python's colorsys with the same saturation cap and brightness.
        #expect(mineral.dark.counterpart(light: true) == ThemePalette(accent: "A8D4E0", background: "CEE9F5"))
        #expect(mineral.light.counterpart(light: false) == ThemePalette(accent: "34778C", background: "1E1E1F"))
        let red = ThemePalette(accent: "FFFFFF", background: "FF0000")
        #expect(red.counterpart(light: true).background == "F5CECE")
        #expect(red.counterpart(light: false).background == "1F1A1A")
        #expect(ThemePalette(accent: "FFFFFF", background: "808080").counterpart(light: true).background == "F5F5F5")
    }

    // MARK: - Storage format

    @Test func themesEncodeAsTheMacOSAppStoresThem() throws {
        let theme = PlayerTheme(id: "custom:1", name: "Night", light: .init(accent: "111111", background: "EEEEEE"),
                                dark: .init(accent: "222222", background: "101010"))
        let object = try #require(JSONSerialization.jsonObject(with: JSONEncoder().encode(theme)) as? [String: Any])
        #expect(Set(object.keys) == ["id", "name", "light", "dark"])
        #expect(object["id"] as? String == "custom:1")
        #expect(object["light"] as? [String: String] == ["accent": "111111", "background": "EEEEEE"])
        #expect(object["dark"] as? [String: String] == ["accent": "222222", "background": "101010"])

        let macOS = #"[{"id":"custom:2","name":"Dusk","light":{"accent":"34778C","background":"E9EEF0"},"dark":{"accent":"A8D4E0","background":"152126"}}]"#
        let decoded = try JSONDecoder().decode([PlayerTheme].self, from: Data(macOS.utf8))
        #expect(decoded == [PlayerTheme(id: "custom:2", name: "Dusk", light: PlayerTheme.builtIns[0].light,
                                        dark: PlayerTheme.builtIns[0].dark)])
        #expect(!decoded[0].isBuiltIn)
    }

    // MARK: - Preferences

    @Test func defaultsToMineralInDarkMode() {
        let preferences = ThemePreferences(defaults: suite())
        #expect(preferences.skin == "Mineral")
        #expect(preferences.appearance == .dark)
        #expect(preferences.customThemes.isEmpty)
        #expect(preferences.currentPalette == PlayerTheme.builtIns[0].dark)
    }

    @Test func appearanceChoosesThePalette() {
        let preferences = ThemePreferences(defaults: suite())
        preferences.skin = "Graphite"
        preferences.appearance = .light
        #expect(preferences.currentPalette == PlayerTheme.builtIns[1].light)
        preferences.appearance = .system
        preferences.systemIsDark = false
        #expect(preferences.resolvedMode == .light)
        preferences.systemIsDark = true
        #expect(preferences.currentPalette == PlayerTheme.builtIns[1].dark)
        #expect(AppearanceMode.allCases.map(\.title) == ["System", "Light", "Dark"])
    }

    @Test func storesSelectionAppearanceAndThemesAsMacOSDoes() throws {
        let defaults = suite()
        defaults.set(["height": 64.0], forKey: "appearancePreferences")
        let preferences = ThemePreferences(defaults: defaults)
        var draft = preferences.draftTheme()
        draft.dark.accent = "FF8800"
        #expect(preferences.saveTheme(draft))
        preferences.appearance = .system

        let stored = try #require(defaults.dictionary(forKey: "appearancePreferences"))
        #expect(stored["skin"] as? String == draft.id)
        #expect(stored["appearance"] as? String == "System")
        #expect(stored["height"] as? Double == 64, "Keys this object doesn't own are kept")
        let saved = try JSONDecoder().decode([PlayerTheme].self, from: try #require(defaults.data(forKey: "themes")))
        #expect(saved == [draft])

        let reloaded = ThemePreferences(defaults: defaults)
        #expect(reloaded.skin == draft.id)
        #expect(reloaded.appearance == .system)
        #expect(reloaded.customThemes == [draft])
    }

    @Test func unknownOrInvalidStoredValuesFallBack() throws {
        let defaults = suite()
        defaults.set(["skin": "custom:gone", "appearance": "Sepia"], forKey: "appearancePreferences")
        let bad = PlayerTheme(id: "custom:bad", name: "Bad", light: .init(accent: "XYZ", background: "EEEEEE"),
                              dark: .init(accent: "222222", background: "101010"))
        let builtIn = PlayerTheme(id: "Mineral", name: "Fake", light: bad.dark, dark: bad.dark)
        defaults.set(try JSONEncoder().encode([bad, builtIn]), forKey: "themes")
        let preferences = ThemePreferences(defaults: defaults)
        #expect(preferences.skin == "Mineral")
        #expect(preferences.appearance == .dark)
        #expect(preferences.customThemes.isEmpty)
    }

    @Test func nameErrorsUseTheMacOSMessages() {
        let preferences = ThemePreferences(defaults: suite())
        #expect(preferences.themeNameError("  ") == "Enter a name for this theme.")
        #expect(preferences.themeNameError(String(repeating: "a", count: 61)) == "Use a name with 60 characters or fewer.")
        #expect(preferences.themeNameError(String(repeating: "a", count: 60)) == nil)
        #expect(preferences.themeNameError("graphite") == "A theme with this name already exists.")
        #expect(preferences.themeNameError("Graphite", excluding: "Graphite") == nil)
        #expect(preferences.themeNameError("Evening") == nil)
    }

    @Test func customizingABuiltInDraftsANumberedCopy() {
        let preferences = ThemePreferences(defaults: suite())
        let first = preferences.draftTheme()
        #expect(first.name == "Mineral Copy")
        #expect(first.id.hasPrefix("custom:"))
        #expect(first.light == PlayerTheme.builtIns[0].light && first.dark == PlayerTheme.builtIns[0].dark)
        #expect(preferences.saveTheme(first))
        preferences.skin = "Mineral"
        #expect(preferences.draftTheme().name == "Mineral Copy 2")
    }

    @Test func editingASavedThemeKeepsItsIdAndDuplicatingCopiesIt() {
        let preferences = ThemePreferences(defaults: suite())
        let saved = preferences.draftTheme()
        preferences.saveTheme(saved)
        #expect(preferences.draftTheme() == saved)
        let duplicate = preferences.draftTheme(copy: true)
        #expect(duplicate.name == "Mineral Copy Copy")
        #expect(duplicate.id != saved.id)
    }

    /// Names of 56 to 60 characters still get a copy name within the limit, numbered when it collides.
    @Test(arguments: 56...60) func duplicatingALongNameStaysWithinTheLimit(length: Int) {
        let preferences = ThemePreferences(defaults: suite())
        var saved = preferences.draftTheme()
        saved.name = String(repeating: "a", count: length)
        #expect(preferences.saveTheme(saved))
        let stem = String(repeating: "a", count: 55)
        let first = preferences.draftTheme(copy: true)
        #expect(first.name == stem + " Copy")
        #expect(preferences.saveTheme(first))
        preferences.skin = saved.id
        let second = preferences.draftTheme(copy: true)
        #expect(second.name == String(repeating: "a", count: 53) + " Copy 2")
        #expect(preferences.saveTheme(second))
        preferences.skin = saved.id
        #expect(preferences.draftTheme(copy: true).name == String(repeating: "a", count: 53) + " Copy 3")
    }

    @Test func savingRejectsBuiltInsAndBadNames() {
        let preferences = ThemePreferences(defaults: suite())
        #expect(!preferences.saveTheme(PlayerTheme.builtIns[0]))
        var draft = preferences.draftTheme()
        draft.name = "paper"
        #expect(!preferences.saveTheme(draft))
        draft.name = "  Dusk  "
        #expect(preferences.saveTheme(draft))
        #expect(preferences.selectedTheme.name == "Dusk")
    }

    /// Customizing Mineral in Dark and saving selects "Mineral Copy" with the new accent; Mineral is unchanged.
    @Test func customizingMineralSavesASelectedCopy() {
        let preferences = ThemePreferences(defaults: suite())
        var draft = preferences.draftTheme()
        var palette = draft.palette(for: preferences.resolvedMode)
        palette.accent = "E05A2B"
        draft.setPalette(palette, for: .dark)
        // The app keeps its theme until the draft is saved.
        #expect(preferences.currentPalette == PlayerTheme.builtIns[0].dark)
        #expect(preferences.saveTheme(draft))
        #expect(preferences.selectedTheme.name == "Mineral Copy")
        #expect(preferences.currentPalette.accent == "E05A2B")
        #expect(preferences.allThemes.first { $0.id == "Mineral" } == PlayerTheme.builtIns[0])
        #expect(PlayerTheme.builtIns[0].dark.accent == "A8D4E0")
    }

    @Test func deletingTheSelectedThemeSwitchesToMineral() {
        let preferences = ThemePreferences(defaults: suite())
        preferences.skin = "Paper"
        let saved = preferences.draftTheme()
        preferences.saveTheme(saved)
        preferences.deleteTheme(id: "Paper")
        #expect(preferences.skin == saved.id, "Built-ins can't be deleted")
        preferences.deleteTheme(id: saved.id)
        #expect(preferences.skin == "Mineral")
        #expect(preferences.customThemes.isEmpty)
    }

    @Test func deletingAnotherThemeKeepsTheSelection() {
        let preferences = ThemePreferences(defaults: suite())
        let saved = preferences.draftTheme()
        preferences.saveTheme(saved)
        preferences.skin = "Graphite"
        preferences.deleteTheme(id: saved.id)
        #expect(preferences.skin == "Graphite")
    }

    @Test func resetSelectsMineralDarkAndKeepsSavedThemes() {
        let defaults = suite()
        let preferences = ThemePreferences(defaults: defaults)
        let saved = preferences.draftTheme()
        preferences.saveTheme(saved)
        preferences.appearance = .light
        preferences.resetTheme()
        #expect(preferences.skin == "Mineral")
        #expect(preferences.appearance == .dark)
        #expect(preferences.customThemes == [saved])
        #expect(ThemePreferences(defaults: defaults).customThemes == [saved])
    }

    #if os(Linux)
    @Test func changesReachDiskWithoutWaitingForShutdown() throws {
        let file = folder.appendingPathComponent(UUID().uuidString)
        let preferences = ThemePreferences(defaults: UserDefaults(suiteName: file.path)!)
        preferences.appearance = .light
        let saved = preferences.draftTheme()
        preferences.saveTheme(saved)
        // A second process reads only what was written to disk.
        let stored = try #require(NSDictionary(contentsOf: file.appendingPathExtension("plist")) as? [String: Any])
        let appearance = try #require(stored["appearancePreferences"] as? [String: Any])
        #expect(appearance["appearance"] as? String == "Light")
        #expect(appearance["skin"] as? String == saved.id)
        #expect(stored["themes"] != nil)
    }
    #endif
}
