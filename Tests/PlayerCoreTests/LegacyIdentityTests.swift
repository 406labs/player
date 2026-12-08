import Foundation
import Testing
@testable import PlayerCore

struct LegacyIdentityTests {
    private static let prefix = "com.406labs.player.legacy-identity-test."

    /// Throwaway domain names so the user's real settings are never touched.
    private func domains() -> (legacy: String, current: String) {
        sweepSettledTestFiles()
        let run = UUID().uuidString
        return ("\(Self.prefix)\(run).old", "\(Self.prefix)\(run).new")
    }

    private func cleanUp(_ names: (legacy: String, current: String)) {
        UserDefaults.standard.removePersistentDomain(forName: names.legacy)
        UserDefaults.standard.removePersistentDomain(forName: names.current)
    }

    /// macOS writes emptied domains back as empty files seconds after removal, so earlier runs' files are deleted here.
    /// Recent files may belong to tests still running.
    private func sweepSettledTestFiles() {
        let directory = LegacyIdentity.preferencesDirectory
        let files = (try? FileManager.default.contentsOfDirectory(at: directory, includingPropertiesForKeys: [.contentModificationDateKey])) ?? []
        for file in files where file.lastPathComponent.hasPrefix(Self.prefix) {
            let modified = (try? file.resourceValues(forKeys: [.contentModificationDateKey]))?.contentModificationDate ?? .distantFuture
            if modified < Date(timeIntervalSinceNow: -60) { try? FileManager.default.removeItem(at: file) }
        }
    }

    private func file(_ domain: String) -> URL {
        LegacyIdentity.preferencesDirectory.appendingPathComponent("\(domain).plist")
    }

    @Test func oldSettingsMoveToTheNewDomain() {
        let names = domains(); defer { cleanUp(names) }
        let defaults = UserDefaults.standard
        defaults.setPersistentDomain(["volume": 40, "theme": "Dark", "recent": ["a.mkv"]], forName: names.legacy)

        #expect(LegacyIdentity.moveDefaults(from: names.legacy, to: names.current))
        let moved = defaults.persistentDomain(forName: names.current)
        #expect(moved?["volume"] as? Int == 40)
        #expect(moved?["theme"] as? String == "Dark")
        #expect(moved?["recent"] as? [String] == ["a.mkv"])
        #expect(defaults.persistentDomain(forName: names.legacy)?.isEmpty ?? true)
        #expect(!LegacyIdentity.moveDefaults(from: names.legacy, to: names.current))
    }

    @Test func settingsAlreadyInTheNewDomainWin() {
        let names = domains(); defer { cleanUp(names) }
        let defaults = UserDefaults.standard
        defaults.setPersistentDomain(["volume": 40, "theme": "Dark"], forName: names.legacy)
        defaults.setPersistentDomain(["theme": "Light"], forName: names.current)

        #expect(LegacyIdentity.moveDefaults(from: names.legacy, to: names.current))
        let moved = defaults.persistentDomain(forName: names.current)
        #expect(moved?["volume"] as? Int == 40)
        #expect(moved?["theme"] as? String == "Light")
        #expect(defaults.persistentDomain(forName: names.legacy)?.isEmpty ?? true)
    }

    @Test func nothingToMoveLeavesTheNewDomainAlone() {
        let names = domains(); defer { cleanUp(names) }
        let defaults = UserDefaults.standard
        defaults.setPersistentDomain(["theme": "Light"], forName: names.current)

        #expect(!LegacyIdentity.moveDefaults(from: names.legacy, to: names.current))
        #expect(defaults.persistentDomain(forName: names.current)?["theme"] as? String == "Light")
        #expect(!LegacyIdentity.moveDefaults(from: names.current, to: names.current))
    }

    @Test func emptyOldSettingsFileIsDeletedOnALaterLaunch() throws {
        let names = domains(); defer { cleanUp(names) }
        let data = try PropertyListSerialization.data(fromPropertyList: [String: Any](), format: .binary, options: 0)
        try data.write(to: file(names.legacy))

        #expect(!LegacyIdentity.moveDefaults(from: names.legacy, to: names.current))
        #expect(!FileManager.default.fileExists(atPath: file(names.legacy).path))
    }

    @Test func defaultHandlersFindTheOldAppsFileTypesOnly() {
        let launchServices: [String: Any] = ["LSHandlers": [
            ["LSHandlerContentType": "org.matroska.mkv", "LSHandlerRoleAll": "com.carlos.player"],
            ["LSHandlerContentType": "public.video", "LSHandlerRoleViewer": "COM.CARLOS.PLAYER"],
            ["LSHandlerContentTagClass": "public.filename-extension", "LSHandlerContentTag": "mkv",
             "LSHandlerRoleAll": "com.carlos.player"],
            ["LSHandlerContentTagClass": "public.mime-type", "LSHandlerContentTag": "video/x-matroska",
             "LSHandlerRoleAll": "com.carlos.player"],
            ["LSHandlerURLScheme": "player", "LSHandlerRoleAll": "com.carlos.player"],
            ["LSHandlerContentType": "public.mp3", "LSHandlerRoleAll": "com.apple.music"],
            ["LSHandlerContentType": "public.mpeg-4", "LSHandlerRoleEditor": "com.carlos.player"],
        ]]
        #expect(LegacyIdentity.defaultHandlers(in: launchServices) == [
            .init(contentType: "org.matroska.mkv"), .init(contentType: "public.video"), .init(filenameExtension: "mkv")])
        #expect(LegacyIdentity.defaultHandlers(in: [:]).isEmpty)
    }
}
