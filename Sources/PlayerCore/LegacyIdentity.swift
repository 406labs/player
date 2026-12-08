import Foundation

/// Earlier versions used the bundle identifier `com.carlos.player`. This moves what macOS saved under it.
public enum LegacyIdentity {
    public static let bundleIdentifier = "com.carlos.player"

    public static var preferencesDirectory: URL {
        FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Preferences", isDirectory: true)
    }

    /// Copies settings the current domain lacks, then empties the old domain once the copy reads back.
    /// Settings already in the current domain win. Returns false when there was nothing to move or the copy did not stick.
    @discardableResult
    public static func moveDefaults(from legacy: String = bundleIdentifier, to current: String,
                                    in defaults: UserDefaults = .standard) -> Bool {
        guard legacy != current else { return false }
        guard let old = defaults.persistentDomain(forName: legacy), !old.isEmpty else {
            // macOS keeps an emptied domain's file and may write it back seconds after removal,
            // so the file is deleted on a later launch, once nothing is pending for it.
            deleteEmptyDomainFile(legacy)
            return false
        }
        let merged = old.merging(defaults.persistentDomain(forName: current) ?? [:]) { _, existing in existing }
        defaults.setPersistentDomain(merged, forName: current)
        guard let saved = defaults.persistentDomain(forName: current), Set(saved.keys).isSuperset(of: old.keys) else { return false }
        defaults.removePersistentDomain(forName: legacy)
        return true
    }

    private static func deleteEmptyDomainFile(_ name: String) {
        #if canImport(Darwin)
        try? FileManager.default.removeItem(at: preferencesDirectory.appendingPathComponent("\(name).plist"))
        #endif
    }

    /// A file type the old app was the default for, by type identifier or filename extension.
    public struct DefaultHandler: Equatable, Sendable {
        public var contentType: String?
        public var filenameExtension: String?
        public init(contentType: String? = nil, filenameExtension: String? = nil) {
            self.contentType = contentType; self.filenameExtension = filenameExtension
        }
    }

    /// Reads Launch Services' saved handlers (`LSHandlers` in com.apple.launchservices.secure.plist).
    /// Launch Services may store bundle identifiers in any case, so they match ignoring case.
    public static func defaultHandlers(of identifier: String = bundleIdentifier, in launchServices: [String: Any]) -> [DefaultHandler] {
        let handlers = launchServices["LSHandlers"] as? [[String: Any]] ?? []
        return handlers.compactMap { handler in
            let roles = ["LSHandlerRoleAll", "LSHandlerRoleViewer"].compactMap { handler[$0] as? String }
            guard roles.contains(where: { $0.caseInsensitiveCompare(identifier) == .orderedSame }) else { return nil }
            if let type = handler["LSHandlerContentType"] as? String { return DefaultHandler(contentType: type) }
            if handler["LSHandlerContentTagClass"] as? String == "public.filename-extension",
               let tag = handler["LSHandlerContentTag"] as? String { return DefaultHandler(filenameExtension: tag) }
            return nil // URL schemes and other tag classes were never Player's.
        }
    }
}
