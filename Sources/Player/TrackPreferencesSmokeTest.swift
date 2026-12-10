import AppKit
import PlayerCore
import PlayerPresentation

@MainActor
func runTrackPreferencesSmokeTest(model: PlayerModel) {
    Task { @MainActor in
        func settle() async { try? await Task.sleep(nanoseconds: 250_000_000) }
        func waitForLoad() async {
            for _ in 0..<40 { if model.loaded { break }; await settle() }
            await settle()
            if model.loaded, !model.paused { model.togglePause() }
        }
        func finish(_ checks: [String: Bool]) {
            if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
               let data = try? JSONSerialization.data(withJSONObject: ["trackPreferenceChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
            NSApp.terminate(nil)
        }
        model.volume = 0
        await waitForLoad()
        guard let first = model.media, model.loaded,
              let spanishAudio = model.audioTracks.first(where: { $0.language == "spa" }),
              let spanishSub = model.subtitleTracks.first(where: { $0.language == "spa" }) else {
            finish(["fixtureLoaded": false]); return
        }
        let folder = first.deletingLastPathComponent()
        let preferences = PlayerPreferences.shared
        var checks = ["defaultsDoNotTeachPreferences": preferences.trackPreferences.isEmpty]
        func selectedLanguage(_ kind: String) -> String? {
            model.tracks.first { $0.kind == kind && $0.id == (kind == "audio" ? model.selectedAudioID : model.selectedSubtitleID) }?.language
        }
        func engineMatchesSelection() -> Bool {
            model.mpv.string("aid") == String(model.selectedAudioID)
                && model.mpv.string("sid") == (model.selectedSubtitleID == 0 ? "no" : String(model.selectedSubtitleID))
        }
        model.chooseAudio(spanishAudio.id, showFeedback: false)
        model.chooseSubtitle(spanishSub.id, showFeedback: false)
        model.nudgeAudio(0.3)
        let learned = preferences.trackPreferences
        checks["manualChoicesLearnLanguages"] = learned.audio?.language == "es" && learned.subtitles?.language == "es"
        let persisted = PlayerPreferences(defaults: UserDefaults(suiteName: SmokeDefaults.shared)!)
        checks["preferencesPersist"] = persisted.trackPreferences == learned && persisted.rememberTrackChoices

        model.navigateFolder(1)
        await waitForLoad()
        checks["nextEpisodeMatchesReorderedTracks"] = model.media?.lastPathComponent == "Episode 2.mkv"
            && selectedLanguage("audio") == "spa" && selectedLanguage("sub") == "spa"
            && model.selectedAudioID != spanishAudio.id && model.selectedSubtitleID != spanishSub.id
            && engineMatchesSelection()
        checks["audioTimingDoesNotCarryAcrossEpisodes"] = model.audioDelay == 0
        checks["automaticSelectionDoesNotLearn"] = preferences.trackPreferences == learned

        model.open(folder.appendingPathComponent("English only.mkv"))
        await waitForLoad()
        checks["unavailableLanguageUsesFileDefault"] = selectedLanguage("audio") == "eng" && engineMatchesSelection()
        checks["fallbackDoesNotForgetLanguage"] = preferences.trackPreferences == learned

        model.open(folder.appendingPathComponent("Episode 3.mkv"))
        await waitForLoad()
        checks["preferredLanguageReturnsWhenAvailable"] = selectedLanguage("audio") == "spa" && selectedLanguage("sub") == "spa"
        model.chooseSubtitle(0, showFeedback: false)
        checks["offIsLearned"] = preferences.trackPreferences.subtitlesOff
        model.open(first)
        await waitForLoad()
        checks["savedFileChoicesAndTimingWin"] = selectedLanguage("audio") == "spa" && selectedLanguage("sub") == "spa"
            && abs(model.audioDelay - 0.3) < 0.01 && engineMatchesSelection()
        checks["restoringFileDoesNotChangePreference"] = preferences.trackPreferences.subtitlesOff

        model.open(folder.appendingPathComponent("Episode 4.mkv"))
        await waitForLoad()
        checks["offCarriesToNewEpisode"] = model.selectedSubtitleID == 0 && engineMatchesSelection()
        let beforeDisabled = preferences.trackPreferences
        preferences.rememberTrackChoices = false
        model.open(folder.appendingPathComponent("Episode 5.mkv"))
        await waitForLoad()
        checks["disabledUsesFileDefault"] = selectedLanguage("audio") == "eng"
        if let english = model.audioTracks.first(where: { $0.language == "eng" }) { model.chooseAudio(english.id, showFeedback: false) }
        if let spanish = model.subtitleTracks.first(where: { $0.language == "spa" }) { model.chooseSubtitle(spanish.id, showFeedback: false) }
        checks["disabledDoesNotLearn"] = preferences.trackPreferences == beforeDisabled
        let disabled = PlayerPreferences(defaults: UserDefaults(suiteName: SmokeDefaults.shared)!)
        checks["disabledSettingPersists"] = !disabled.rememberTrackChoices
        preferences.trackPreferences = TrackPreferences()
        checks["clearPersists"] = PlayerPreferences(defaults: UserDefaults(suiteName: SmokeDefaults.shared)!).trackPreferences.isEmpty

        let timing = folder.appendingPathComponent("timing")
        model.open(timing.appendingPathComponent("Resume.mkv"), at: 60.2)
        await waitForLoad()
        checks["openingInsideLongEmbeddedCueShowsCaption"] = (60..<65).contains(model.mpv.number("time-pos") ?? 0)
            && model.selectedTrack?.externalFile == nil && model.mpv.string("sub-text") == "Long caption"

        let attached = model.addSubtitle(timing.appendingPathComponent("frames.sub"))
        for _ in 0..<20 { if model.cues.count == 3 { break }; await settle() }
        checks["frameBasedTranscriptUsesVideoFrameRate"] = attached && model.cues.map(\.start) == [1, 30, 60]
            && model.cues.last?.end == 60.6
        checks["noVisibleWindows"] = !NSApp.windows.contains(where: \.isVisible)
        finish(checks)
    }
}
