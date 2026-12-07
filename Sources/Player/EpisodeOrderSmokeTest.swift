import AppKit
import Combine
import PlayerCore
import PlayerPresentation

/// Exercise the asynchronous Play Next File path with offline TVmaze responses.
@MainActor
func runEpisodeOrderSmokeTest(model: PlayerModel, window: NSWindow) {
    model.volume = 0
    Task { @MainActor in
        func settle() async { try? await Task.sleep(for: .milliseconds(50)) }
        func waitForPlayback(_ url: URL) async -> Bool {
            for _ in 0..<80 {
                if model.media == url, model.loaded, model.mpv.path == url.path, model.position > 0.15, !model.paused {
                    return true
                }
                await settle()
            }
            return false
        }
        let preferences = PlayerPreferences.shared
        let savedOrder = preferences.tvmazeEpisodeOrder
        let savedService = TVmazeService.shared
        defer {
            preferences.tvmazeEpisodeOrder = savedOrder
            TVmazeService.shared = savedService
        }
        let directory = model.media!.deletingLastPathComponent()
        let current = directory.appendingPathComponent("Northern.Lights.S02E04.mkv")
        let next = directory.appendingPathComponent("Northern.Lights.S02E05.mkv")
        let history = PlaybackHistoryStore(file: directory.appendingPathComponent("Completed-history.json"))
        try? history.recordOpened(current, position: 24, duration: 24)
        let folder = PlaybackHistoryFolder.groups(in: history.entries, query: "").first!
        var checks: [String: Bool] = ["completedEntryOffersNext": folder.lastPlayed.isFinished]
        // Observation reports synchronously on the mutating thread. Record violations
        // even if a hidden window happens to tolerate an off-main title update.
        let observations = EpisodeOrderThreadProbe()
        let mediaSubscription = ObservationProbe({ _ = model.media }) { observations.record() }
        let orderSubscription = ObservationProbe({ _ = model.episodeOrder }) { observations.record() }
        defer { mediaSubscription.cancel(); orderSubscription.cancel() }

        preferences.tvmazeEpisodeOrder = true
        TVmazeSmokeStub.install()
        for attempt in 1...3 {
            model.showHistory()
            model.continueWatching(folder)
            checks["asyncNextStartsPlayback-\(attempt)"] = await waitForPlayback(next)
            for _ in 0..<40 {
                if model.episodeOrder != nil { break }
                await settle()
            }
            checks["episodeOrderPrepared-\(attempt)"] = model.episodeOrder?.catalog.episodes.count == 8
            checks["nextUpdatesWindowTitle-\(attempt)"] = window.title == next.deletingPathExtension().lastPathComponent
        }

        // An unavailable service still crosses an async boundary before falling
        // back to filename order; the fallback must also open on the main thread.
        model.showHistory()
        TVmazeService.shared = TVmazeService(http: TVmazeHTTP(directory: nil) { _ in
            try await Task.sleep(for: .milliseconds(100))
            throw URLError(.notConnectedToInternet)
        }, matchFile: nil)
        model.continueWatching(folder)
        checks["failedLookupStillPlaysNext"] = await waitForPlayback(next)
        checks["failedLookupUpdatesWindowTitle"] = window.title == next.deletingPathExtension().lastPathComponent
        checks["asyncModelUpdatesStayOnMainThread"] = observations.allOnMainThread
        let output = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"]!
        let result: [String: Any] = ["passed": checks.values.allSatisfy { $0 }, "episodeOrderChecks": checks]
        try? JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys])
            .write(to: URL(fileURLWithPath: output))
        NSApp.terminate(nil)
    }
}

private final class EpisodeOrderThreadProbe {
    private let lock = NSLock()
    private var valid = true
    func record() {
        lock.lock(); defer { lock.unlock() }
        valid = valid && Thread.isMainThread
    }
    var allOnMainThread: Bool {
        lock.lock(); defer { lock.unlock() }
        return valid
    }
}
