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

    @Test func appearanceChoicesMapToTheStyleManagerSchemes() {
        let choice = SettingsText.appearance
        #expect(choice.titles == ["System", "Light", "Dark"])
        #expect(choice.index(of: .dark) == 2)
        #expect(choice.value(at: 1) == .light)
        #expect(SettingsText.colorScheme(.system) == ADW_COLOR_SCHEME_DEFAULT)
        #expect(SettingsText.colorScheme(.light) == ADW_COLOR_SCHEME_FORCE_LIGHT)
        #expect(SettingsText.colorScheme(.dark) == ADW_COLOR_SCHEME_FORCE_DARK)
    }

    @Test func renderingQualityRowExplainsTheChosenMode() {
        #expect(SettingsText.qualityDetail(.automatic) == VideoRenderingQuality.automatic.detail)
        #expect(SettingsText.qualityCaption == "Applies immediately, including during playback.")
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
