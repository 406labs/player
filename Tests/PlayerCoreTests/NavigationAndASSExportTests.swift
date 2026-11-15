import Foundation
import Testing
@testable import PlayerCore

@Suite struct NavigationAndASSExportTests {
    @Test func timestamps() {
        #expect(PlaybackNavigation.time(" 1:02:03.5 ") == 3723.5)
        #expect(PlaybackNavigation.time("90") == 90)
        #expect(PlaybackNavigation.time("1:30") == 90)
        for text in ["", "1:60", "-2", "NaN", "1::3", "1.5:20", "1:2:3:4"] { #expect(PlaybackNavigation.time(text) == nil) }
    }
    let source = "[Script Info]\nTitle: Test\n[V4+ Styles]\nFormat: Name, Fontname\nStyle: Default,Arial\n[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\nDialogue: 0,0:00:02.00,0:00:04.00,Default,,0,0,0,,{\\i1}Hello, world!\\NSecond line\n"
    @Test func offsetPreservesStylesAndText() throws {
        let output = try ASSExport.retime(source, sync: .init(offset: 1.25))
        #expect(output == source.replacingOccurrences(of: "0:00:02.00,0:00:04.00", with: "0:00:03.25,0:00:05.25"))
    }
    @Test func followingShiftPreservesStylesAndEarlierCueEnd() throws {
        let input = source + "Dialogue: 0,0:00:03.00,0:00:05.00,Default,,0,0,0,,{\\b1}Later\n"
        var sync = SubtitleSync()
        sync.shiftFollowing(from: 3, by: 2)
        let output = try ASSExport.retime(input, sync: sync)
        #expect(output.hasPrefix(source))
        #expect(output.contains("0:00:05.00,0:00:07.00,Default,,0,0,0,,{\\b1}Later"))
    }
    @Test func driftScalesKaraokeAndAnimation() throws {
        let input = source.replacingOccurrences(of: "{\\i1}", with: "{\\k20\\fad(100,200)\\t(0,500,\\fs40)}")
        let output = try ASSExport.retime(input, sync: .init(offset: 1, rate: 2))
        #expect(output.contains("0:00:05.00,0:00:09.00"))
        #expect(output.contains("{\\k40\\fad(200,400)\\t(0,1000,\\fs40)}"))
    }
    @Test func negativeTimesAndWindowsNewlines() throws {
        let output = try ASSExport.retime(source.replacingOccurrences(of: "\n", with: "\r\n"), sync: .init(offset: -3))
        #expect(output.contains("0:00:00.00,0:00:01.00"))
        #expect(output.contains("\r\nStyle: Default,Arial\r\n"))
        #expect(throws: ASSExport.ExportError.self) { try ASSExport.retime("[Events]\nDialogue: invalid", sync: .init()) }
    }
}
