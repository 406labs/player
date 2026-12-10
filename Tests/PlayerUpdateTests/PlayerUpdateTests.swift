import Testing
import Foundation
@testable import Player

struct PlayerUpdateTests {
    let hash = String(repeating: "a", count: 64)

    func release(_ tag: String = "v0.10.0", digest: String? = nil, prerelease: Bool = false) -> PlayerRelease {
        PlayerRelease(tag_name: tag, draft: false, prerelease: prerelease, assets: [
            .init(name: "Player-0.10.0-macOS-arm64.zip", digest: digest ?? "sha256:\(hash)", size: 3)
        ])
    }

    @Test func stableReleaseSelection() throws {
        let download = try #require(try release().update(installed: "0.2.0", architecture: "arm64"))
        #expect(download.url.absoluteString == "https://github.com/406labs/player/releases/download/v0.10.0/Player-0.10.0-macOS-arm64.zip")
        #expect(download.sha256 == hash)
        #expect(try release().update(installed: "0.10.0") == nil)
        #expect(try release().update(installed: "1.0.0") == nil)
        #expect(try release().update(installed: "0.10.0-rc.1", architecture: "arm64") != nil)
        #expect(throws: UpdateProblem.self) { try release().update(installed: "0.2.0", architecture: "x86_64") }
        #expect(throws: UpdateProblem.self) { try release(digest: "sha256:123").update(installed: "0.2.0", architecture: "arm64") }
        #expect(throws: UpdateProblem.self) { try release("vgarbage").update(installed: "0.2.0") }
        #expect(throws: UpdateProblem.self) { try release(prerelease: true).update(installed: "0.2.0") }
    }

    @Test func corruptDownloadRejectedBeforeExtraction() async throws {
        let zip = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: zip) }
        let download = try #require(try release().update(installed: "0.2.0", architecture: "arm64"))
        for bytes in ["ab", "abc"] {
            try Data(bytes.utf8).write(to: zip)
            await #expect(throws: UpdateProblem.self) {
                try await UpdateInstaller.stage(zip: zip, release: download, target: zip.deletingLastPathComponent().appendingPathComponent("Player.app"))
            }
        }
    }
}
