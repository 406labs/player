import Foundation
import Testing
import PlayerCore
@testable import PlayerPresentation

struct PlatformEnvironmentTests {
    @Test func dataRootLayoutMatchesTheMacOSFolders() {
        let root = URL(fileURLWithPath: "/data/Player", isDirectory: true)
        let cache = URL(fileURLWithPath: "/cache/Player", isDirectory: true)
        let storage = StorageLocations(dataRoot: root, cacheRoot: cache, playbackAttribute: "user.406labs.player.playback")
        #expect(storage.playbackRecords.path == "/data/Player/Playback")
        #expect(storage.historyFile.path == "/data/Player/History.json")
        #expect(storage.introCache.path == "/data/Player/Intros")
        #expect(storage.episodeCache.path == "/cache/Player/TVmaze")
        #expect(storage.playbackAttribute == "user.406labs.player.playback")
    }

    @Test func defaultServicesAreHarmlessNoOps() {
        let storage = StorageLocations(dataRoot: URL(fileURLWithPath: "/tmp/a"), cacheRoot: URL(fileURLWithPath: "/tmp/b"))
        let environment = PlatformEnvironment(scheduler: ManualScheduler(), storage: storage, capabilities: .none)
        environment.displaySleep.setInhibited(true)
        environment.revealer.reveal([URL(fileURLWithPath: "/tmp/a/file.mkv")])
        #expect(!environment.revealer.openFolder(URL(fileURLWithPath: "/tmp/a")))
        environment.windowTitle.setTitle("Episode 1")
        environment.fileManagerProgress.saveProgress(media: URL(fileURLWithPath: "/tmp/a/file.mkv"), position: 10, duration: 100)
        var picked: URL? = URL(fileURLWithPath: "/unexpected")
        environment.filePicker.pickMedia(title: "Open media", extensions: ["mkv"]) { picked = $0 }
        #expect(picked == nil)
        #expect(environment.powerSource.isOnACPower)
    }
}
