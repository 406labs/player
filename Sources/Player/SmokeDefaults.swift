import Foundation

/// Smoke-test settings live as files in a throwaway folder, never in ~/Library/Preferences:
/// macOS keeps an empty file there for every settings domain ever created, even after it is removed.
enum SmokeDefaults {
    /// smoke-test.sh points this into its fixture folder, which it deletes on exit.
    static let directory: URL = {
        let url = ProcessInfo.processInfo.environment["PLAYER_SMOKE_DEFAULTS"].map { URL(fileURLWithPath: $0, isDirectory: true) }
            ?? FileManager.default.temporaryDirectory.appendingPathComponent("player-smoke-defaults", isDirectory: true)
        try? FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        return url
    }()

    /// A suite name that UserDefaults treats as a file path inside `directory`.
    static func suite(_ name: String) -> String { directory.appendingPathComponent(name).path }

    /// Settings shared by the whole smoke run in place of the user's real settings.
    static var shared: String { suite("smoke-preferences") }
}
