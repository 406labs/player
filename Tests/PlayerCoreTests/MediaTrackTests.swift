import Testing
@testable import PlayerCore

struct MediaTrackTests {
    @Test func codecOnlyTitleGetsTrackIdentityWithoutInventingLanguage() {
        let track = MediaTrack(["id": 2, "type": "sub", "title": "srt", "codec": "subrip"])
        #expect(track.title == "Subtitle 2 · SUBRIP")
        #expect(track.key == "embedded:2:subrip:srt")
    }

    @Test func languageAndTrackNamesAreReadableWhileSavedKeysStayCompatible() {
        let track = MediaTrack(["id": 1, "type": "audio", "lang": "eng", "title": "Commentary", "codec": "aac", "ff-index": 3])
        #expect(track.title == "English · Commentary · AAC")
        #expect(track.key == "embedded:3:aac:Commentary · eng")
        let subtitle = MediaTrack(["id": 3, "type": "sub", "lang": "spa", "codec": "srt", "forced": true])
        #expect(subtitle.title == "Spanish · Subtitle 3 · SRT · Forced")
        #expect(subtitle.key == "embedded:3:srt:spa")
    }

    @Test func externalSubtitlesUseFilenameAndKeepPathKey() {
        let track = MediaTrack(["id": 4, "type": "sub", "title": "srt", "external-filename": "/tmp/Episode.es.srt", "codec": "srt"])
        #expect(track.title == "Episode.es.srt")
        #expect(track.key == "external:/tmp/Episode.es.srt")
    }

    @Test func untitledTracksRemainDistinct() {
        let first = MediaTrack(["id": 1, "type": "sub"])
        let second = MediaTrack(["id": 2, "type": "sub", "lang": "und"])
        #expect(first.title == "Subtitle 1")
        #expect(second.title == "Subtitle 2")
        #expect(first.key == "embedded:1::Subtitle 1")
    }
}
