import Foundation
import Testing
@testable import PlayerGTK

struct IndicatorIconsTests {
    /// Every symbol literal the model passes to `showIndicator`, including both arms of a ternary.
    private func modelSymbols() throws -> Set<String> {
        let source = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
            .appendingPathComponent("Sources/PlayerPresentation/PlayerModel.swift")
        let text = try String(contentsOf: source, encoding: .utf8)
        let call = try Regex(#"showIndicator\(symbol:([^"]*?(?:"[^"]*"[^"]*?)*?),\s*text:"#)
        let literal = try Regex(#""([^"]+)""#)
        var symbols: Set<String> = []
        for match in text.matches(of: call) {
            let argument = String(text[match.range])
            for string in argument.matches(of: literal) { symbols.insert(String(string.output[1].substring ?? "")) }
        }
        return symbols
    }

    @Test func everySymbolTheModelUsesHasAnIcon() throws {
        let symbols = try modelSymbols()
        #expect(symbols.count > 15)
        for symbol in symbols {
            #expect(IndicatorIcons.table[symbol] != nil, "No icon for \(symbol)")
            #expect(IndicatorIcons.name(for: symbol).hasSuffix("-symbolic"))
        }
    }

    @Test func unknownSymbolFallsBack() {
        #expect(IndicatorIcons.name(for: "not.a.symbol") == IndicatorIcons.fallback)
    }

    @Test func tableHasNoStaleEntries() throws {
        let symbols = try modelSymbols()
        #expect(Set(IndicatorIcons.table.keys).subtracting(symbols).isEmpty)
    }
}
