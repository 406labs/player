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
        // A running old Player could save settings mid-copy; try again on the next launch.
        guard NSRunningApplication.runningApplications(withBundleIdentifier: LegacyIdentity.bundleIdentifier).isEmpty else { return }
        LegacyIdentity.moveDefaults(to: current)
        restoreDefaultApps()
    }

    private static func restoreDefaultApps() {
        let defaults = UserDefaults.standard
        guard !defaults.bool(forKey: restoredDefaultAppsKey) else { return }
        let file = FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent("Library/Preferences/com.apple.LaunchServices/com.apple.launchservices.secure.plist")
        var launchServices: [String: Any] = [:]
        if FileManager.default.fileExists(atPath: file.path) {
            // A read or parse failure leaves the flag unset so the next launch tries again.
            guard let data = try? Data(contentsOf: file),
                  let parsed = try? PropertyListSerialization.propertyList(from: data, format: nil) as? [String: Any] else { return }
            launchServices = parsed
        }
        // Once only from here, even if macOS declines, so the user is never asked twice.
        defaults.set(true, forKey: restoredDefaultAppsKey)
        // An extension entry can resolve to a type that also has its own entry, so each type is set once.
        var seen = Set<String>()
        for handler in LegacyIdentity.defaultHandlers(in: launchServices) {
            guard let type = handler.contentType.flatMap({ UTType($0) })
                    ?? handler.filenameExtension.flatMap({ UTType(filenameExtension: $0) }),
                  seen.insert(type.identifier).inserted else { continue }
            NSWorkspace.shared.setDefaultApplication(at: Bundle.main.bundleURL, toOpen: type) { error in
                if let error { logger.error("Could not restore Player as the default app for \(type.identifier, privacy: .public): \(error.localizedDescription, privacy: .public)") }
            }
        }
    }
}
