import CAdwaita
import CGtk4
import Foundation
import Testing
@testable import PlayerGTK

struct LinuxEnvironmentTests {
    private let home = URL(fileURLWithPath: "/home/viewer", isDirectory: true)

    @Test func xdgDirectoriesHoldPlayerData() {
        let storage = LinuxEnvironment.storage(environment: ["XDG_DATA_HOME": "/tmp/x", "XDG_CACHE_HOME": "/tmp/c"], home: home)
        #expect(storage.playbackRecords.path == "/tmp/x/Player/Playback")
        #expect(storage.historyFile.path == "/tmp/x/Player/History.json")
        #expect(storage.episodeCache.path == "/tmp/c/Player/TVmaze")
        #expect(storage.playbackAttribute == "user.406labs.player.playback")
    }

    @Test func unsetDirectoriesFallBackToTheHomeFolder() {
        let storage = LinuxEnvironment.storage(environment: [:], home: home)
        #expect(storage.playbackRecords.path == "/home/viewer/.local/share/Player/Playback")
        #expect(storage.introCache.path == "/home/viewer/.local/share/Player/Intros")
    }

    @Test func relativeXDGPathsAreIgnored() {
        let storage = LinuxEnvironment.storage(environment: ["XDG_DATA_HOME": "relative/data"], home: home)
        #expect(storage.historyFile.path == "/home/viewer/.local/share/Player/History.json")
    }

    @Test func introDetectionAndTranscriptsAreOnAmongTheHelperToolFeatures() {
        let capabilities = LinuxEnvironment.capabilities
        #expect(capabilities.introDetection)
        #expect(capabilities.transcriptExtraction)
        #expect(!capabilities.episodeOrdering)
        #expect(!capabilities.fileManagerProgress)
        #expect(!capabilities.subtitleStyling)
    }

    @Test func onlyLlvmpipeCountsAsSoftwareRendering() {
        #expect(SoftwareRenderer.isLlvmpipe("llvmpipe (LLVM 22.1.2, 128 bits)"))
        #expect(SoftwareRenderer.isLlvmpipe("LLVMPIPE"))
        #expect(!SoftwareRenderer.isLlvmpipe("softpipe"))
        #expect(!SoftwareRenderer.isLlvmpipe("Mesa Intel(R) UHD Graphics 620 (KBL GT2)"))
        #expect(!SoftwareRenderer.isLlvmpipe("AMD Radeon RX 6600 (radeonsi, navi23, LLVM 17.0.6)"))
        #expect(!SoftwareRenderer.isLlvmpipe(""))
    }

    @Test func filesAreShownInTheDesktopFileManager() {
        let application = adw_application_new("app.player.Tests", GApplicationFlags(rawValue: 0))!
        defer { g_object_unref(gpointer(application)) }
        #expect(LinuxEnvironment.make(application: application).revealer is LinuxFileRevealer)
    }
}
