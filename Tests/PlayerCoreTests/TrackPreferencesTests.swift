import Foundation
import Testing
@testable import PlayerCore

struct TrackPreferencesTests {
    private func track(_ id: Int, language: String? = "eng", kind: String = "sub",
                       title: String = "", extra: [String: Any] = [:]) -> MediaTrack {
        var raw: [String: Any] = ["id": id, "type": kind, "title": title]
        raw["lang"] = language
        raw.merge(extra) { _, new in new }
        return MediaTrack(raw)
    }

    @Test func languageSurvivesReorderingAndDifferentCodecs() throws {
        var preferences = TrackPreferences()
        preferences.rememberAudio(track(2, language: "spa", kind: "audio", extra: ["codec": "aac"]))
        let tracks = [track(1, language: "es", kind: "audio", extra: ["codec": "ac3"]),
                      track(2, kind: "audio", extra: ["selected": true])]
        #expect(preferences.audioID(in: tracks, savedKey: nil) == 1)
        let reloaded = try JSONDecoder().decode(TrackPreferences.self, from: JSONEncoder().encode(preferences))
        #expect(reloaded == preferences)
        #expect(reloaded.audioID(in: tracks, savedKey: nil) == 1)
    }

    @Test func savedFileChoicesWinIncludingOff() {
        var preferences = TrackPreferences()
        let english = track(1), spanish = track(2, language: "spa")
        preferences.rememberSubtitles(spanish)
        #expect(preferences.subtitleID(in: [english, spanish], savedKey: english.key) == 1)
        #expect(preferences.subtitleID(in: [english, spanish], savedKey: "off") == 0)
        preferences.rememberSubtitles(nil)
        #expect(preferences.subtitleID(in: [english, spanish], savedKey: english.key) == 1)
        #expect(preferences.subtitleID(in: [english, spanish], savedKey: nil) == 0)
        preferences.rememberAudio(spanish)
        #expect(preferences.audioID(in: [english, spanish], savedKey: english.key) == 1)
    }

    @Test func absentLanguageFallsBackWithoutForgettingPreference() {
        var preferences = TrackPreferences()
        preferences.rememberSubtitles(track(2, language: "spa"))
        #expect(preferences.subtitleID(in: [track(2)], savedKey: nil) == nil)
        #expect(preferences.subtitleID(in: [track(5, language: "spa")], savedKey: "missing") == 5)
    }

    @Test func forcedAndAccessibilityTracksAreNotInterchangeable() {
        let full = track(4)
        let forced = track(1, extra: ["forced": true, "default": true])
        let sdh = track(2, title: "English SDH")
        let cc = track(3, extra: ["hearing-impaired": true])
        #expect(TrackPreference(track: full)?.match(in: [forced, sdh, full])?.id == 4)
        #expect(TrackPreference(track: forced)?.match(in: [full, forced])?.id == 1)
        #expect(TrackPreference(track: sdh)?.match(in: [forced, full, cc])?.id == 3)
        #expect(TrackPreference(track: full)?.match(in: [forced, sdh]) == nil)
    }

    @Test func audioCommentaryAndDescriptionsAreSeparate() {
        let main = track(3, kind: "audio")
        let commentary = track(1, kind: "audio", title: "Director's Commentary")
        let description = track(2, kind: "audio", extra: ["visual-impaired": true])
        #expect(TrackPreference(track: main)?.match(in: [commentary, description, main])?.id == 3)
        #expect(TrackPreference(track: commentary)?.match(in: [main, commentary])?.id == 1)
        #expect(TrackPreference(track: description)?.match(in: [main]) == nil)
    }

    @Test func duplicateLanguagesPreferTitleThenDefaultWithStableTies() {
        let choice = TrackPreference(track: track(7, title: "Full dialogue"))!
        #expect(choice.match(in: [track(1, extra: ["default": true]), track(4, title: "Full dialogue")])?.id == 4)
        #expect(choice.match(in: [track(1), track(4, extra: ["default": true])])?.id == 4)
        #expect(choice.match(in: [track(9), track(2)])?.id == 9)
    }

    @Test func untaggedSelectionClearsPreviousChoiceAndDoesNotLearnTrackNumbers() {
        var preferences = TrackPreferences()
        preferences.rememberAudio(track(2, language: "spa", kind: "audio"))
        preferences.rememberAudio(track(2, language: nil, kind: "audio"))
        #expect(preferences.audio == nil)
        for language in [nil, "", "und", "unknown", "zxx", "mul"] as [String?] {
            #expect(TrackPreference(track: track(2, language: language)) == nil)
        }
        preferences.rememberSubtitles(nil)
        preferences.rememberSubtitles(track(2, language: nil, extra: ["external-filename": "/tmp/episode.srt"]))
        #expect(!preferences.subtitlesOff)
        #expect(preferences.subtitles == nil)
    }

    @Test func commonLanguageAliasesMatch() {
        for (first, second) in [("eng", "en"), ("spa", "es"), ("fre", "fra"), ("ger", "deu"), ("pt-BR", "por")] {
            #expect(TrackPreference(track: track(1, language: first))?.match(in: [track(5, language: second)])?.id == 5)
        }
    }
}
