import Foundation
import Testing
@testable import PlayerCore

#if os(Linux)
struct ExternalToolTests {
    @Test func onLinuxAToolBesideTheExecutableWinsOverTheSystemOne() throws {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent("tools-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: directory) }
        let executable = directory.appendingPathComponent("Player")
        let directories = ExternalTool.searchDirectories(executable: executable)
        #expect(ExternalTool.path("sh", in: directories) == "/usr/bin/sh")
        let bundled = directory.appendingPathComponent("sh")
        try Data("#!/bin/sh\n".utf8).write(to: bundled)
        try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: bundled.path)
        #expect(ExternalTool.path("sh", in: directories) == bundled.path)
    }
}
#endif
