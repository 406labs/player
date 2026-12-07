import Foundation
import Testing
import PlayerCore
@testable import PlayerPresentation

struct PlaybackPreferencesTests {
    private func suite() -> UserDefaults {
        let name = "player.tests.\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: name)!
        defaults.removePersistentDomain(forName: name)
        return defaults
    }

    @Test func readsTheDictionaryMacOSWrites() {
        let defaults = suite()
        defaults.set(["rememberVolume": true, "volume": 35.0, "unmutedVolume": 60.0, "rememberTrackChoices": false,
                      "nextFileBehavior": "always", "timelinePreviews": false, "subtitleSize": 52.0,
                      "subtitleOutline": 3.0, "subtitleBackground": 0.5, "subtitlePosition": 90.0, "overrideASS": true],
                     forKey: "playbackPreferences")
        let preferences = PlaybackPreferences(defaults: defaults)
        #expect(preferences.storedVolume == 35)
        #expect(preferences.unmutedVolume == 60)
        #expect(!preferences.rememberTrackChoices)
        #expect(preferences.nextFileBehavior == .always)
        #expect(preferences.subtitleSize == 52)
        #expect(preferences.subtitleBackground == 0.5)
        #expect(preferences.overrideASS)
    }

    @Test func volumePersistsAcrossInstancesAndKeepsOtherKeys() {
        let defaults = suite()
        defaults.set(["timelinePreviews": false], forKey: "playbackPreferences")
        let first = PlaybackPreferences(defaults: defaults)
        first.storedVolume = 42
        #expect(PlaybackPreferences(defaults: defaults).storedVolume == 42)
        #expect(defaults.dictionary(forKey: "playbackPreferences")?["timelinePreviews"] as? Bool == false)
    }

    @Test func trackPreferencesRoundTrip() throws {
        let defaults = suite()
        var choices = TrackPreferences()
        choices.rememberAudio(MediaTrack(["id": 2, "type": "audio", "lang": "spa", "title": "Spanish"]))
        defaults.set(try JSONEncoder().encode(choices), forKey: "trackPreferences")
        #expect(PlaybackPreferences(defaults: defaults).trackPreferences == choices)
    }

    @Test func outOfRangeValuesAreClamped() {
        let defaults = suite()
        defaults.set(["volume": 400.0, "subtitleSize": 2.0], forKey: "playbackPreferences")
        let preferences = PlaybackPreferences(defaults: defaults)
        #expect(preferences.storedVolume == 100)
        #expect(preferences.subtitleSize == 16)
    }

    @Test func changesNotifyTheModel() {
        let preferences = PlaybackPreferences(defaults: suite())
        var notified = 0
        let first = preferences.changed.subscribe { notified += 1 }
        let second = preferences.changed.subscribe { notified += 10 }
        preferences.subtitleSize = 48
        #expect(notified == 11, "Every model sharing the settings is told")
        first.cancel(); second.cancel()
    }
}
