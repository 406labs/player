import Foundation
import Testing
@testable import PlayerCore

struct SubtitleDecodingTests {
    let source = "1\r\n00:01:06,762 --> 00:01:09,230\r\nFirst line.\r\n\r\n2\r\n00:01:09,281 --> 00:01:10,231\r\n¿Qué?\r\n\r\n3\r\n00:01:10,282 --> 00:01:13,067\r\nMañana — café.\r\n"

    @Test func westernEncodingKeepsAccentedCuesAndPunctuation() throws {
        let bytes = try #require(source.data(using: .windowsCP1252))
        #expect(String(data: bytes, encoding: .utf8) == nil)
        let decoded = try #require(Subtitles.decode(bytes))
        let cues = Subtitles.parse(decoded)
        #expect(cues.count == 3)
        #expect(cues[1].text == "¿Qué?")
        #expect(cues[1].start == 69.281)
        #expect(cues[2].text == "Mañana — café.")
        #expect(Subtitles.activeCueIDs(cues, at: 69.5, sync: .init()) == [1])
    }

    @Test func unicodeEncodingsRetainTheSameCues() throws {
        for encoding in [String.Encoding.utf8, .utf16, .utf32] {
            let bytes = try #require(source.data(using: encoding))
            let decoded = try #require(Subtitles.decode(bytes))
            #expect(Subtitles.parse(decoded) == Subtitles.parse(source))
        }
    }
}
