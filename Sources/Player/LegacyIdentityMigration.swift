import AppKit
import OSLog
import PlayerCore
import UniformTypeIdentifiers

/// Moves settings and default-app choices saved under the old bundle identifier. Runs before anything reads a setting.
enum LegacyIdentityMigration {
    private static let restoredDefaultAppsKey = "restoredLegacyDefaultApps"
    private static let logger = Logger(subsystem: "com.406labs.player", category: "LegacyIdentityMigration")

    static func run() {
        // Smoke tests run the built app and must never touch the user's real settings.
        guard !CommandLine.arguments.contains("--smoke-test"), let current = Bundle.main.bundleIdentifier,
              current != LegacyIdentity.bundleIdentifier else { return }
        LegacyIdentity.moveDefaults(to: current)
        restoreDefaultApps()
    }

    private static func restoreDefaultApps() {
        let defaults = UserDefaults.standard
        guard !defaults.bool(forKey: restoredDefaultAppsKey) else { return }
        // Once only, even if macOS declines, so the user is never asked twice.
        defaults.set(true, forKey: restoredDefaultAppsKey)
        let file = FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent("Library/Preferences/com.apple.LaunchServices/com.apple.launchservices.secure.plist")
        guard let data = try? Data(contentsOf: file),
              let launchServices = try? PropertyListSerialization.propertyList(from: data, format: nil) as? [String: Any] else { return }
        for handler in LegacyIdentity.defaultHandlers(in: launchServices) {
            guard let type = handler.contentType.flatMap({ UTType($0) })
                    ?? handler.filenameExtension.flatMap({ UTType(filenameExtension: $0) }) else { continue }
            NSWorkspace.shared.setDefaultApplication(at: Bundle.main.bundleURL, toOpen: type) { error in
                if let error { logger.error("Could not restore Player as the default app for \(type.identifier, privacy: .public): \(error.localizedDescription, privacy: .public)") }
            }
        }
    }
}
