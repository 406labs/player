import Security
import SwiftUI
import PlayerCore
import PlayerPresentation

final class MemoryCredentialStorage: CredentialStorage {
    var data: Data?
    var reads = 0
    var writes = 0
    var denyRead = false
    var denyWrite = false
    func read() throws -> Data? {
        reads += 1
        if denyRead { throw CredentialStoreError.keychain(-128) }
        return data
    }
    func write(_ data: Data) throws {
        writes += 1
        if denyWrite { throw CredentialStoreError.keychain(-128) }
        self.data = data
    }
}

@MainActor
func credentialStoreChecks() -> [String: Bool] {
    var checks: [String: Bool] = [:]
    let legacy = Data(#"{"apiKey":"test-key","login":{"token":"test-token"},"username":"Test user"}"#.utf8)
    let storage = MemoryCredentialStorage(); storage.data = legacy
    let store = AppCredentialStore(storage: storage)
    do {
        let first = try store.load()
        _ = try store.load()
        checks["credentialsReadOnceWithoutMigrationWrite"] = storage.reads == 1 && storage.writes == 0
            && first.openSubtitles.apiKey == "test-key" && first.openSubtitles.login?.token == "test-token"
        try store.saveOpenSubtitles(first.openSubtitles)
        let saved = try JSONDecoder().decode(AppCredentials.self, from: storage.data!)
        checks["credentialsUpgradeInPlaceToAppDocument"] = saved.version == 1 && saved.openSubtitles.username == "Test user" && storage.reads == 1
        let reopened = AppCredentialStore(storage: storage)
        checks["credentialsSurviveRelaunch"] = try reopened.load().openSubtitles.login?.token == "test-token"
        storage.denyWrite = true
        do { try store.saveOpenSubtitles(.init()); checks["failedCredentialWritePreservesSession"] = false }
        catch { checks["failedCredentialWritePreservesSession"] = try store.load().openSubtitles.apiKey == "test-key" }
        storage.denyWrite = false
        try store.saveOpenSubtitles(.init(apiKey: "test-key", login: nil, username: ""))
        checks["signOutPersistsKeyWithoutToken"] = try AppCredentialStore(storage: storage).load().openSubtitles.login == nil
            && AppCredentialStore(storage: storage).load().openSubtitles.apiKey == "test-key"
        try store.saveOpenSubtitles(.init())
        checks["removeCredentialsClearsStoredSecrets"] = try AppCredentialStore(storage: storage).load().openSubtitles.apiKey.isEmpty
    } catch { checks["credentialStoreRoundTrip"] = false }

    for name in ["denied", "corrupt", "future"] {
        let unsafe = MemoryCredentialStorage()
        unsafe.data = name == "future" ? Data(#"{"version":99,"openSubtitles":{"apiKey":"test","username":""}}"#.utf8) : Data("invalid".utf8)
        unsafe.denyRead = name == "denied"
        let untouched = unsafe.data
        do { try AppCredentialStore(storage: unsafe).saveOpenSubtitles(.init()); checks["credentialFailureDoesNotOverwrite-\(name)"] = false }
        catch { checks["credentialFailureDoesNotOverwrite-\(name)"] = unsafe.data == untouched && unsafe.writes == 0 }
    }
    checks.merge(keychainServiceMigrationChecks()) { _, new in new }
    return checks
}

/// Uses throwaway service names in the real Keychain so the user's own item is never touched.
func keychainServiceMigrationChecks() -> [String: Bool] {
    let run = UUID().uuidString
    let storage = KeychainCredentialStorage(service: "com.406labs.player.migration-test.\(run)",
                                            legacyService: "com.406labs.player.migration-test-legacy.\(run)")
    let legacy = KeychainCredentialStorage(service: storage.legacyService!, legacyService: nil)
    let current = KeychainCredentialStorage(service: storage.service, legacyService: nil)
    defer {
        for service in [storage.service, storage.legacyService!] {
            SecItemDelete([kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: service,
                           kSecAttrAccount as String: "credentials"] as CFDictionary)
        }
    }
    var checks: [String: Bool] = [:]
    let saved = Data(#"{"version":1,"openSubtitles":{"apiKey":"test-key","username":""}}"#.utf8)
    do {
        try legacy.write(saved)
        checks["keychainLegacyItemStillReads"] = try storage.read() == saved
        checks["keychainLegacyItemMovesToNewService"] = try current.read() == saved && legacy.read() == nil
        try legacy.write(Data("stale".utf8))
        checks["keychainNewServiceWinsOverLegacy"] = try storage.read() == saved
    } catch { checks["keychainServiceMigration"] = false }
    return checks
}
