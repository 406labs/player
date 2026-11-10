import Testing
@testable import PlayerCore

struct SubtitleSearchTests {
    private func cue(_ id: Int, _ text: String) -> SubtitleCue {
        SubtitleCue(id: id, start: Double(id), end: Double(id + 1), text: text)
    }

    @Test func matchesAllWordsInAnyOrderAndKeepsSubtitleOrder() {
        let cues = [cue(0, "World, say hello!"), cue(1, "Hello there"), cue(2, "Hello wonderful world")]
        #expect(Subtitles.search(cues, query: "hello world").map(\.id) == [0, 2])
        #expect(Subtitles.search(cues, query: "world hello").map(\.id) == [0, 2])
        #expect(Subtitles.search(cues, query: "hello missing").isEmpty)
    }

    @Test func ignoresPunctuationCaseAccentsAndExtraWhitespace() {
        let cues = [cue(0, "¡TÚ puedes!\nNo, no pierdas la ocasión."), cue(1, "You can’t stop.")]
        #expect(Subtitles.search(cues, query: "  OCASION?!\t tú  ").map(\.id) == [0])
        #expect(Subtitles.search(cues, query: "stop can't").map(\.id) == [1])
        #expect(Subtitles.search(cues, query: "cant stop").map(\.id) == [1])
    }

    @Test func searchesVisibleTextAndSupportsPartialWords() {
        let cues = [cue(0, "<i>Your timing</i> is remembered."), cue(1, "<font color=\"red\">Wait!</font>")]
        #expect(Subtitles.search(cues, query: "rem tim").map(\.id) == [0])
        #expect(Subtitles.search(cues, query: "font red").isEmpty)
    }

    @Test func emptyOrPunctuationOnlyQueryShowsAllAndRepeatsAreHarmless() {
        let cues = [cue(0, "Hello"), cue(1, "World")]
        for query in ["", " \n\t ", "?! — 😊"] {
            #expect(Subtitles.search(cues, query: query) == cues)
        }
        #expect(Subtitles.search(cues, query: "hello hello").map(\.id) == [0])
    }

    @Test func preservesNumbersAndNonLatinLetters() {
        let cues = [cue(0, "Episode 42 starts now"), cue(1, "你好 世界")]
        #expect(Subtitles.search(cues, query: "42 episode").map(\.id) == [0])
        #expect(Subtitles.search(cues, query: "世界 你好").map(\.id) == [1])
    }
}
