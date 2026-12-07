#if os(macOS)
import Darwin
import Foundation
import Testing
@testable import PlayerCore

struct FinderTagsTests {
    private func fixture(_ body: (URL, URL) throws -> Void) throws {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: directory) }
        let first = directory.appendingPathComponent("first.mkv")
        let second = directory.appendingPathComponent("second.mkv")
        try Data().write(to: first); try Data().write(to: second)
        try body(first, second)
    }

    private func setInfo(_ info: Data, on file: URL) throws {
        let result = info.withUnsafeBytes {
            setxattr(file.path, "com.apple.FinderInfo", $0.baseAddress, info.count, 0, 0)
        }
        try #require(result == 0)
    }

    private func readInfo(_ file: URL) throws -> Data {
        var info = Data(count: 32)
        let result = info.withUnsafeMutableBytes {
            getxattr(file.path, "com.apple.FinderInfo", $0.baseAddress, 32, 0, 0)
        }
        try #require(result == 32)
        return info
    }

    @Test func movingTagClearsItsLegacyColorAndPreservesOtherFinderFlags() throws {
        try fixture { first, second in
            var info = Data(count: 32)
            info[8] = 0x04; info[9] = 0x48; info[16] = 0x01
            try setInfo(info, on: first)
            try FinderTags.write(["last-seen\n4", "Favorite\n6"], to: first)
            try FinderTags.markLastSeen(second, color: .red)
            info[9] = 0x40
            #expect(try readInfo(first) == info)
            #expect(try FinderTags.read(first) == ["Favorite\n6"])
            #expect(try FinderTags.read(second) == ["last-seen\n6"])
        }
    }

    @Test func preservesUnrelatedAndUnattributedLegacyColors() throws {
        for tags in [["last-seen\n4", "Blue\n4"], ["last-seen\n2"], [String]()] {
            try fixture { first, second in
                var info = Data(count: 32); info[9] = 8
                try setInfo(info, on: first)
                try FinderTags.write(tags, to: first)
                try FinderTags.markLastSeen(second)
                #expect(try readInfo(first) == info)
                #expect(try FinderTags.read(first) == tags.filter { !$0.hasPrefix("last-seen\n") })
            }
        }
    }

    @Test(arguments: FinderTagColor.allCases)
    func recolorsCurrentTagAndRemovesDuplicates(color: FinderTagColor) throws {
        try fixture { first, _ in
            var info = Data(count: 32); info[9] = 0x48
            try setInfo(info, on: first)
            try FinderTags.write(["Favorite\n2", "last-seen\n4", "last-seen"], to: first)
            try FinderTags.markLastSeen(first, color: color)
            let expected = color == .none ? "last-seen" : "last-seen\n\(color.rawValue)"
            #expect(try FinderTags.read(first) == ["Favorite\n2", expected])
            info[9] = 0x40
            #expect(try readInfo(first) == info)
            try FinderTags.markLastSeen(first, color: color)
            #expect(try FinderTags.read(first) == ["Favorite\n2", expected])
        }
    }
}
#endif
