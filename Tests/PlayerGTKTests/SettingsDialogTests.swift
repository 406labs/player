import CAdwaita
import Foundation
import Testing
import PlayerCore
import PlayerEngine
import PlayerPresentation
@testable import PlayerGTK

struct SettingsDialogTests {
    @Test func renderingQualityChoicesFollowTheMacOSOrder() {
        let choice = SettingsText.quality
        #expect(choice.titles == ["Efficient", "High Quality", "Automatic"])
        for (index, quality) in [VideoRenderingQuality.efficient, .highQuality, .automatic].enumerated() {
            #expect(choice.index(of: quality) == UInt32(index))
            #expect(choice.value(at: UInt32(index)) == quality)
        }
        #expect(choice.value(at: 3) == nil)
    }

    @Test func nextFileChoicesUseTheMenuTitles() {
        let choice = SettingsText.nextFile
        #expect(choice.titles == ["Ask every time", "Always load next", "Return to history", "Never load next"])
        for (index, behavior) in [NextFileBehavior.ask, .always, .history, .never].enumerated() {
            #expect(choice.index(of: behavior) == UInt32(index))
            #expect(choice.value(at: UInt32(index)) == behavior)
        }
    }

    @Test func storageLimitChoicesOfferDontSaveAndMegabytes() {
        let choice = SettingsText.storageLimit
        #expect(choice.titles == ["Don't save", "25 MB", "50 MB", "100 MB", "250 MB", "500 MB", "1000 MB"])
        #expect(choice.index(of: 0) == 0)
        #expect(choice.index(of: 100) == 3)
        #expect(choice.index(of: 1000) == 6)
        #expect(choice.value(at: 1) == 25)
        #expect(choice.value(at: 6) == 1000)
    }

    /// Light and Dark force the style the palette needs; System leaves it to GNOME and follows its setting.
    @Test func appearanceChoosesTheStyleManagerSchemeAndPalette() throws {
        let file = FileManager.default.temporaryDirectory.appendingPathComponent("player-settings-\(UUID().uuidString)")
        defer { try? FileManager.default.removeItem(at: file.appendingPathExtension("plist")) }
        let defaults = try #require(UserDefaults(suiteName: file.path))
        let themes = ThemePreferences(defaults: defaults)
        themes.systemIsDark = true
        themes.appearance = .light
        #expect(ThemeStyle.colorScheme(themes.appearance, palette: themes.currentPalette) == ADW_COLOR_SCHEME_FORCE_LIGHT)
        #expect(themes.currentPalette == PlayerTheme.builtIns[0].light)
        themes.appearance = .dark
        #expect(ThemeStyle.colorScheme(themes.appearance, palette: themes.currentPalette) == ADW_COLOR_SCHEME_FORCE_DARK)
        themes.appearance = .system
        #expect(ThemeStyle.colorScheme(themes.appearance, palette: themes.currentPalette) == ADW_COLOR_SCHEME_DEFAULT)
        #expect(themes.currentPalette == PlayerTheme.builtIns[0].dark)
        // A "light" palette with a dark background still needs the dark style.
        let night = ThemePalette(accent: "A8D4E0", background: "101010")
        #expect(ThemeStyle.colorScheme(.light, palette: night) == ADW_COLOR_SCHEME_FORCE_DARK)
    }

    @Test func styleSheetCarriesThePaletteColors() {
        let mineral = PlayerTheme.builtIns[0].dark
        let css = ThemeStyle.css(for: mineral, variables: false)
        #expect(css.contains("@define-color accent_bg_color #A8D4E0;"))
        #expect(css.contains("@define-color accent_color #A8D4E0;"))
        #expect(css.contains("@define-color accent_fg_color #000000;"))
        for name in ["window", "view", "headerbar", "dialog"] {
            #expect(css.contains("@define-color \(name)_bg_color #152126;"), "\(name)")
            #expect(css.contains("@define-color \(name)_fg_color #FFFFFF;"), "\(name)")
        }
        for name in ["sidebar", "card", "popover"] {
            #expect(css.contains("@define-color \(name)_fg_color #FFFFFF;"), "\(name)")
        }
        #expect(css.contains("@define-color card_bg_color rgba(255, 255, 255, 0.08);"))
        #expect(!css.contains("--"), "GTK 4.14 can't parse CSS variables")

        let paper = ThemeStyle.css(for: PlayerTheme.builtIns[2].light, variables: true)
        #expect(paper.contains("@define-color window_bg_color #EEECE7;"))
        #expect(paper.contains("@define-color window_fg_color #000000;"))
        #expect(paper.contains("@define-color accent_fg_color #FFFFFF;"))
        #expect(paper.contains("  --accent-bg-color: #956329;"))
        #expect(paper.contains("  --window-bg-color: #EEECE7;"))
        #expect(paper.contains("  --window-fg-color: #000000;"))
        #expect(paper.contains("  --card-bg-color: rgba(0, 0, 0, 0.045);"))
    }

    @Test func everySurfaceTakesThePalette() {
        let names = Set(ThemeStyle.colors(for: PlayerTheme.builtIns[1].dark).map(\.name))
        for surface in ["accent", "window", "view", "headerbar", "card", "popover", "dialog", "sidebar"] {
            #expect(names.contains(surface == "accent" ? "accent_bg_color" : "\(surface)_bg_color"), "\(surface)")
            #expect(names.contains("\(surface)_fg_color"), "\(surface)")
        }
        #expect(names.isSuperset(of: ["accent_color", "headerbar_backdrop_color", "sidebar_backdrop_color"]))
    }

    @Test func themeWordingMatchesMacOS() {
        #expect(SettingsText.editTheme(PlayerTheme.builtIns[0]) == "Customize\u{2026}")
        let saved = PlayerTheme(id: "custom:1", name: "Dusk", light: PlayerTheme.builtIns[0].light, dark: PlayerTheme.builtIns[0].dark)
        #expect(SettingsText.editTheme(saved) == "Edit theme\u{2026}")
        #expect(SettingsText.deleteHeading(saved) == "Delete \u{201C}Dusk\u{201D}?")
        #expect(SettingsText.deleteBody == "Player will switch to Mineral. This saved theme will be removed.")
        #expect(SettingsText.themeCaption == "Selecting a theme applies it immediately. Customize both palettes before saving.")
        #expect(SettingsText.resetAppearanceHelp == "Use Mineral in Dark mode. Your saved themes are kept.")
    }

    @Test func renderingQualityRowExplainsTheChosenMode() {
        #expect(SettingsText.qualityDetail(.automatic, softwareRendering: false) == VideoRenderingQuality.automatic.detail)
        #expect(SettingsText.qualityCaption == "Applies immediately, including during playback.")
    }

    @Test func onSoftwareRenderingTheQualityRowSaysEfficientIsUsed() {
        let note = "This computer renders video in software, so Player uses Efficient to avoid picture faults."
        for quality in VideoRenderingQuality.allCases {
            #expect(SettingsText.qualityDetail(quality, softwareRendering: false) == quality.detail)
            #expect(SettingsText.qualityDetail(quality, softwareRendering: true) == quality.detail + " " + note)
        }
    }

    @Test func trackSummaryReadsFileDefaultAndOff() {
        var preferences = TrackPreferences()
        #expect(SettingsText.audioSummary(preferences) == "Audio: File default")
        #expect(SettingsText.subtitlesSummary(preferences) == "Subtitles: File default")
        #expect(!SettingsText.canClearTrackChoices(preferences))
        preferences.rememberSubtitles(nil)
        #expect(SettingsText.subtitlesSummary(preferences) == "Subtitles: Off")
        #expect(SettingsText.canClearTrackChoices(preferences))
    }

    @Test func trackSummaryNamesTheRememberedLanguageAndType() {
        var preferences = TrackPreferences()
        preferences.rememberAudio(MediaTrack(["id": 1, "type": "audio", "lang": "jpn", "forced": true]))
        #expect(SettingsText.audioSummary(preferences) == "Audio: Japanese \u{00B7} Forced")
        #expect(SettingsText.subtitlesSummary(preferences) == "Subtitles: File default")
        #expect(SettingsText.canClearTrackChoices(preferences))
    }

    @Test func storageUsageReadsCalculatingUntilMeasured() {
        #expect(SettingsText.storageUsage(nil) == "Used: calculating\u{2026}")
        #expect(SettingsText.storageUsage(12_000_000) == "Used: 12 MB")
    }

    @Test func clearingFingerprintsNeedsAMeasuredNonEmptyStoreAndNoWorkInFlight() {
        #expect(SettingsText.canClearFingerprints(bytes: 12_000_000, updating: false))
        #expect(!SettingsText.canClearFingerprints(bytes: 12_000_000, updating: true))
        #expect(!SettingsText.canClearFingerprints(bytes: 0, updating: false))
        #expect(!SettingsText.canClearFingerprints(bytes: nil, updating: false))
    }

    @Test func storageHelpFollowsTheLimit() {
        #expect(SettingsText.storageHelp(megabytes: 0) == "Fingerprints aren\u{2019}t saved. Detection still works with nearby episodes.")
        #expect(SettingsText.storageHelp(megabytes: 100)
                == "Save fingerprints to recognize intros and outros. Least recently used data is removed when the cache is full.")
    }

    /// Records the budget instead of setting the process-wide one, which parallel intro tests rely on.
    @Test func theStoredLimitBecomesTheAppsFingerprintBudget() throws {
        let player = try LoadedPlayer()
        player.settings.fingerprintStorageMB = 25
        let storage = FingerprintStorage(directory: player.root.appendingPathComponent("Intros"), scheduler: player.scheduler,
                                         queue: DispatchQueue(label: "settings-dialog-tests"))
        var budget: Int?
        FingerprintLimit.follow(player.settings, storage: storage, bridge: ObservationBridge(scheduler: player.scheduler),
                                apply: { budget = $0 })
        #expect(budget == 25_000_000)
        player.settings.fingerprintStorageMB = 0
        player.scheduler.advance(by: 0)
        #expect(budget == 0)
        player.settings.resetPlayback()
        player.scheduler.advance(by: 0)
        #expect(budget == 100_000_000)
    }

    /// With automatic intro skipping on, playback entering a detected intro seeks past it once;
    /// after seeking back into it, the intro plays.
    @Test func automaticSkippingSeeksPastADetectedIntroOnce() throws {
        let player = try LoadedPlayer(capabilities: LinuxEnvironment.capabilities)
        player.settings.autoSkipIntros = true
        player.force(intro: IntroInterval(start: 70, end: 160))
        func play(at time: Double) {
            player.engine.numbers["time-pos"] = time
            player.scheduler.advance(by: 0.2)
        }
        play(at: 60)
        #expect(player.model.position == 60)
        play(at: 75)
        #expect(player.model.position == 160)
        #expect(player.model.indicator?.text == "Intro skipped")
        player.model.seek(90)
        player.engine.numbers["time-pos"] = 90
        // Let the seek settle, then keep playing through the intro.
        player.scheduler.advance(by: 1)
        for time in stride(from: 95.0, through: 150, by: 5) {
            play(at: time)
            #expect(player.model.position == time)
        }
    }
}
