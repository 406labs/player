import Foundation
import Testing
import PlayerCore
@testable import PlayerPresentation

/// Settings live as files in a folder each test deletes, never in ~/Library/Preferences:
/// macOS keeps an empty file there for every settings domain ever created, even after it is removed.
final class PlaybackPreferencesTests {
    private let folder = FileManager.default.temporaryDirectory
        .appendingPathComponent("player-preferences-\(UUID().uuidString)", isDirectory: true)

    init() throws { try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true) }

    deinit { try? FileManager.default.removeItem(at: folder) }

    /// Fresh, empty settings. A suite named by an absolute path is stored as a file at that path.
    private func suite() -> UserDefaults {
        UserDefaults(suiteName: folder.appendingPathComponent(UUID().uuidString).path)!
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
