import Foundation
import Security
import PlayerCore
import PlayerPresentation

struct OpenSubtitlesCredentials: Codable {
    var apiKey = ""
    var login: OpenSubtitlesLogin?
    var username = ""
}

/// All app secrets live in one versioned JSON document. Non-secret preferences stay in UserDefaults.
struct AppCredentials: Codable {
    var version = 1
    var openSubtitles = OpenSubtitlesCredentials()

    static func decode(_ data: Data) throws -> Self {
        let decoder = JSONDecoder()
        if let document = try? decoder.decode(Self.self, from: data) {
            guard document.version == 1 else { throw CredentialStoreError.unsupportedVersion }
            return document
        }
        // Read the old OpenSubtitles-only JSON in place; upgrade on the next explicit save.
        return Self(openSubtitles: try decoder.decode(OpenSubtitlesCredentials.self, from: data))
    }
}

enum CredentialStoreError: LocalizedError {
    case keychain(OSStatus), unsupportedVersion
    var errorDescription: String? {
        switch self {
        case .keychain(let status): return "Could not access Player credentials in Keychain (\(status))."
        case .unsupportedVersion: return "These credentials were saved by a newer version of Player. Update Player to use them."
        }
    }
}

protocol CredentialStorage {
    func read() throws -> Data?
    func write(_ data: Data) throws
}

struct KeychainCredentialStorage: CredentialStorage {
    static let service = "com.406labs.player.opensubtitles"
    /// Earlier versions saved here. Read once and moved to `service`.
    static let legacyService = "com.carlos.player.opensubtitles"
    var service = Self.service
    /// nil turns the fallback off.
    var legacyService: String? = Self.legacyService

    // Keep the account and update in place so saves do not create a second item or request deletion access.
    private func query(_ service: String) -> [String: Any] {
        [kSecClass as String: kSecClassGenericPassword,
         kSecAttrService as String: service, kSecAttrAccount as String: "credentials"]
    }
    private func copy(from service: String) throws -> Data? {
        var request = query(service)
        request[kSecReturnData as String] = true
        request[kSecMatchLimit as String] = kSecMatchLimitOne
        var value: CFTypeRef?
        let status = SecItemCopyMatching(request as CFDictionary, &value)
        if status == errSecItemNotFound { return nil }
        guard status == errSecSuccess, let data = value as? Data else { throw CredentialStoreError.keychain(status) }
        return data
    }
    func read() throws -> Data? {
        if let data = try copy(from: service) { return data }
        guard let legacyService, let data = try copy(from: legacyService) else { return nil }
        // Add rather than update, so credentials another Player process saved meanwhile are never overwritten.
        switch add(data) {
        case errSecSuccess: SecItemDelete(query(legacyService) as CFDictionary)
        case errSecDuplicateItem: return try copy(from: service) ?? data
        default: break // The old item still holds the credentials; the next launch retries.
        }
        return data
    }
    func write(_ data: Data) throws {
        var status = SecItemUpdate(query(service) as CFDictionary, attributes(data) as CFDictionary)
        if status == errSecItemNotFound { status = add(data) }
        guard status == errSecSuccess else { throw CredentialStoreError.keychain(status) }
    }
    private func attributes(_ data: Data) -> [String: Any] {
        [kSecValueData as String: data, kSecAttrLabel as String: "Player credentials"]
    }
    private func add(_ data: Data) -> OSStatus {
        var item = query(service).merging(attributes(data)) { _, new in new }
        item[kSecAttrAccessible as String] = kSecAttrAccessibleWhenUnlockedThisDeviceOnly
        return SecItemAdd(item as CFDictionary, nil)
    }
}

@MainActor
final class AppCredentialStore {
    static let shared = AppCredentialStore(storage: KeychainCredentialStorage())
    private let storage: CredentialStorage
    private var cached: AppCredentials?
    init(storage: CredentialStorage) { self.storage = storage }
    func load() throws -> AppCredentials {
        if let cached { return cached }
        let result = try storage.read().map(AppCredentials.decode) ?? AppCredentials()
        cached = result
        return result
    }
    func saveOpenSubtitles(_ credentials: OpenSubtitlesCredentials) throws {
        var document = try load() // Never overwrite an unreadable or denied item.
        document.openSubtitles = credentials
        try storage.write(JSONEncoder().encode(document))
        cached = document // Keep the old state if writing fails.
    }
}
