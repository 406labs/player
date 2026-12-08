import Foundation
import Security
import PlayerCore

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
    var legacyService = Self.legacyService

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
        guard let data = try copy(from: legacyService) else { return nil }
        // Delete the old item only once the new one holds the data; if the copy fails, the next launch retries.
        if (try? write(data)) != nil { SecItemDelete(query(legacyService) as CFDictionary) }
        return data
    }
    func write(_ data: Data) throws {
        let attributes: [String: Any] = [kSecValueData as String: data, kSecAttrLabel as String: "Player credentials"]
        var status = SecItemUpdate(query(service) as CFDictionary, attributes as CFDictionary)
        if status == errSecItemNotFound {
            var item = query(service).merging(attributes) { _, new in new }
            item[kSecAttrAccessible as String] = kSecAttrAccessibleWhenUnlockedThisDeviceOnly
            status = SecItemAdd(item as CFDictionary, nil)
        }
        guard status == errSecSuccess else { throw CredentialStoreError.keychain(status) }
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
