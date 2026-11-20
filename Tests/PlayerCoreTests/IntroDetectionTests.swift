import Foundation
import Testing
@testable import PlayerCore

struct IntroDetectionTests {
    @Test func outroChaptersPreserveFollowingScenesAndCanEndAtEOF() {
        let chapters: [(title: String, time: Double)] = [("OP", 20), ("Story", 110), ("ED", 1200), ("After credits", 1290)]
        #expect(IntroDetection.chapter(chapters, duration: 1400, kind: .outro) == IntroInterval(start: 1200, end: 1290))
        #expect(IntroDetection.chapter([("Credits", 1300)], duration: 1400, kind: .outro) == IntroInterval(start: 1300, end: 1400))
        #expect(IntroDetection.chapter([("Opening Credits", 20), ("Story", 110)], duration: 1400, kind: .outro) == nil)
        #expect(IntroDetection.chapter([("Credits", 100), ("Story", 160)], duration: 1400, kind: .outro) == nil)
        #expect(IntroDetection.chapter([("ED", 1200), ("Credits", 1290)], duration: 1400, kind: .outro) == nil)
    }

    @Test func chaptersRequireExplicitNamesAndAnEnd() {
        #expect(IntroDetection.chapter([(title: "Chapter 1", time: 0), ("Story", 90)], duration: 1400) == nil)
        #expect(IntroDetection.chapter([(title: "OP", time: 45), ("Episode", 135)], duration: 1400) == IntroInterval(start: 45, end: 135))
        #expect(IntroDetection.chapter([(title: "Opening", time: 45)], duration: 1400) == nil)
        #expect(IntroDetection.chapter([(title: "Intro", time: 100), ("Story", 20)], duration: 1400) == nil)
        #expect(IntroDetection.chapter([(title: "OP", time: 0), ("Story", 90), ("Opening", 200), ("Story", 290)], duration: 1400) == nil)
    }

    @Test func episodeGroupingSeparatesShowsSeasonsAndSpecials() throws {
        let a = try #require(IntroEpisode(filename: "Suits S04E01.mp4"))
        let b = try #require(IntroEpisode(filename: "Suits.S04E02.1080p.mkv"))
        #expect(a.group == b.group)
        #expect(a.number == 1 && b.number == 2)
        #expect(a.group != IntroEpisode(filename: "Suits S03E01.mkv")?.group)
        #expect(a.group != IntroEpisode(filename: "Other S04E01.mkv")?.group)
        #expect(IntroEpisode(filename: "[Release] Anime Name - 03 [1080p].mkv")?.number == 3)
        #expect(IntroEpisode(filename: "Movie 2026.mp4") == nil)
        #expect(IntroEpisode(filename: "Suits S04E01E02.mkv") == nil)
        #expect(IntroEpisode(filename: "Episode 01.mkv") == nil)
        let apothecary = try #require(IntroEpisode(filename: "🇯🇵_THE_APOTHECARY_DIARIES_S3_Episodio_56_Sub_Es_Latino_🇲🇽.mp4"))
        #expect(apothecary.group == IntroEpisode(filename: "The Apothecary Diaries S03E08.mp4")?.group)
        #expect(apothecary.number == 56) // Preserve the explicit number; do not guess absolute/season offsets.
        #expect(IntroEpisode(filename: "The Apothecary Diaries S3 Episode 57.mp4")?.group == apothecary.group)
        #expect(IntroEpisode(filename: "The Apothecary Diaries S2 Episodio 56.mp4")?.group != apothecary.group)
        #expect(IntroEpisode(filename: "The Apothecary Diaries Episodio 56.mp4") == nil)
        #expect(IntroEpisode(filename: "The Apothecary Diaries S3 Episodio 56-57.mp4") == nil)
    }

    private func noise(_ count: Int, seed: UInt64) -> [UInt32] {
        var state = seed
        return (0..<count).map { _ in
            state = state &* 6364136223846793005 &+ 1442695040888963407
            return UInt32(truncatingIfNeeded: state >> 16)
        }
    }

    @Test func matchesIntroAfterDifferentColdOpens() throws {
        let theme = noise(600, seed: 42)
        let a = noise(400, seed: 1) + theme + noise(400, seed: 2)
        let b = noise(700, seed: 3) + theme.map { $0 ^ 3 } + noise(300, seed: 4)
        let matches = IntroDetection.matches(a, b)
        let intro = try #require(matches.first)
        #expect(abs(intro.start - 400 * IntroDetection.step) < 2)
        #expect(abs(intro.end - (1000 * IntroDetection.step + IntroDetection.delay)) < 2)
        #expect(matches.count == 1)
    }
    @Test func duplicateRecordingCheckRejectsReencodesButNotSharedThemes() {
        let original = noise(2000, seed: 1)
        #expect(IntroDetection.sameRecording(original, original.map { $0 ^ 3 }))
        #expect(IntroDetection.sameRecording(original, noise(40, seed: 2) + original.map { $0 ^ 7 }))
        let theme = noise(600, seed: 3)
        #expect(!IntroDetection.sameRecording(noise(700, seed: 4) + theme + noise(700, seed: 5),
                                             noise(720, seed: 6) + theme + noise(680, seed: 7)))
    }

    @Test func rejectsLogosSilenceDifferentThemesAndTruncatedMatches() {
        let logo = noise(60, seed: 42)
        #expect(IntroDetection.matches(logo + noise(500, seed: 1), logo + noise(500, seed: 2)).isEmpty)
        #expect(IntroDetection.matches(Array(repeating: 0, count: 800), Array(repeating: 0, count: 800)).isEmpty)
        #expect(IntroDetection.matches(noise(1000, seed: 1), noise(1000, seed: 2)).isEmpty)
        let theme = noise(600, seed: 42)
        #expect(IntroDetection.matches(noise(200, seed: 1) + theme, noise(300, seed: 2) + theme).isEmpty)
    }

    @Test func terminalOutrosNeedBothRealEndsAndAnObservedStart() throws {
        let theme = noise(600, seed: 42)
        let a = noise(400, seed: 1) + theme
        let b = noise(600, seed: 2) + theme
        let endA = Double(a.count) * IntroDetection.step + IntroDetection.delay
        let endB = Double(b.count) * IntroDetection.step + IntroDetection.delay
        #expect(IntroDetection.matches(a, b).isEmpty)
        #expect(IntroDetection.matches(a, b, kind: .outro).isEmpty)
        #expect(IntroDetection.matches(a, b, kind: .outro, endTimes: (endA + 20, endB + 20)).isEmpty)
        let terminal = try #require(IntroDetection.matches(a, b, kind: .outro, endTimes: (endA, endB)).first)
        #expect(abs(terminal.start - 400 * IntroDetection.step) < 2)
        #expect(terminal.end == endA)
        #expect(IntroDetection.matches(a, b + noise(100, seed: 5), kind: .outro,
                                      endTimes: (endA, endB + 100 * IntroDetection.step)).isEmpty)
        #expect(IntroDetection.matches(theme, theme, kind: .outro, endTimes: (75, 75)).isEmpty)
    }

    @Test func repeatedPhrasesInsideAnOpeningDoNotMakeItAmbiguous() throws {
        let phrase = noise(220, seed: 42)
        let theme = phrase + noise(100, seed: 43) + phrase + noise(180, seed: 44)
        let primary = noise(400, seed: 1) + theme + noise(300, seed: 2)
        let reference = noise(600, seed: 3) + theme + noise(300, seed: 4)
        let matches = IntroDetection.matches(primary, reference)
        #expect(matches.count == 1)
        let interval = try #require(matches.first)
        #expect(abs(interval.start - 400 * IntroDetection.step) < 2)
        #expect(abs(interval.end - (1120 * IntroDetection.step + IntroDetection.delay / 2)) < 2)
        // A separate repeated scene must still remain a competing candidate.
        let scene = noise(240, seed: 50)
        let separate = IntroDetection.matches(primary + scene + noise(100, seed: 5),
                                              reference + scene + noise(100, seed: 6))
        #expect(separate.count == 2)
        #expect(IntroDetection.consensus([separate, separate]) == nil)
    }

    @Test func consensusNeedsTwoReferencesAndRejectsAmbiguousRepeatedScenes() {
        let a = IntroInterval(start: 60, end: 150)
        let b = IntroInterval(start: 61, end: 151)
        #expect(IntroDetection.consensus([[a]]) == nil)
        #expect(IntroDetection.consensus([[a], [b]]) == IntroInterval(start: 61, end: 150))
        let scene = IntroInterval(start: 200, end: 230)
        #expect(IntroDetection.consensus([[a, scene], [b, scene]]) == nil)
    }
    @Test func strongPairsRequireQualityAndUnambiguousMatchesInBothDirections() throws {
        let theme = noise(600, seed: 91)
        let a = noise(300, seed: 1) + theme + noise(400, seed: 2)
        let b = noise(450, seed: 3) + theme.map { $0 ^ 1 } + noise(350, seed: 4)
        #expect(try #require(IntroDetection.strongPair(a, b)).primary == IntroDetection.matches(a, b).first)
        let weaker = noise(450, seed: 3) + theme.map { $0 ^ 31 } + noise(350, seed: 4)
        #expect(IntroDetection.matches(a, weaker).count == 1)
        #expect(IntroDetection.strongPair(a, weaker) == nil)
        let candidates = IntroDetection.matches(a, weaker)
        #expect(IntroDetection.consensus([candidates]) == nil)
        #expect(IntroDetection.consensus([candidates, candidates]) != nil)
        let repeated = noise(450, seed: 3) + theme + noise(350, seed: 4) + theme + noise(300, seed: 5)
        #expect(IntroDetection.strongPair(a, repeated) == nil)
        let scene = noise(220, seed: 6)
        #expect(IntroDetection.strongPair(a + scene + noise(200, seed: 7), b + scene + noise(200, seed: 8)) == nil)
        let logo = noise(200, seed: 9)
        #expect(IntroDetection.strongPair(noise(200, seed: 1) + logo + noise(200, seed: 2),
                                         noise(300, seed: 3) + logo + noise(200, seed: 4)) == nil)
        #expect(IntroDetection.strongPair(a, a.map { $0 ^ 1 }) == nil)
    }
}
