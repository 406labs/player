import Foundation
import PlayerCore

final class FinderTracking {
    private let queue = DispatchQueue(label: "player.finder", qos: .utility)
    private var lastWritten: [URL: Int] = [:]
    private var commentsDenied = false
    private let settingsLock = NSLock()
    private var tagsEnabled = false
    private var commentsEnabled = false
    var onError: ((String) -> Void)?

    /// Update immediately so queued work honors newly disabled integrations.
    func configure(tags: Bool, comments: Bool) -> (tags: Bool, comments: Bool) {
        let enabled = settingsLock.withLock {
            let enabled = (tags: tags && !tagsEnabled, comments: comments && !commentsEnabled)
            tagsEnabled = tags; commentsEnabled = comments
            return enabled
        }
        if enabled.comments {
            queue.async { [self] in commentsDenied = false; lastWritten.removeAll() }
        }
        return enabled
    }

    func markOpened(_ media: URL) {
        queue.async { [self] in
            guard settingsLock.withLock({ tagsEnabled }) else { return }
            do {
                try FinderTags.markLastSeen(media)
            } catch { report("Finder tags: \(error.localizedDescription)") }
        }
    }

    func saveProgress(media: URL, position: Double, duration: Double) {
        guard let percent = WatchProgress.percent(position: position, duration: duration) else { return }
        queue.async { [self] in
            guard settingsLock.withLock({ commentsEnabled }) else { return }
            guard !commentsDenied, lastWritten[media] != percent else { return }
            guard let script = Bundle.main.url(forResource: "FinderProgress", withExtension: "applescript")
                ?? Bundle.module.url(forResource: "FinderProgress", withExtension: "applescript") else { return }
            let process = Process()
            process.executableURL = URL(fileURLWithPath: "/usr/bin/osascript")
            process.arguments = [script.path, media.path, "\(percent)%"]
            let errorPipe = Pipe(); process.standardError = errorPipe
            process.standardOutput = FileHandle.nullDevice
            do {
                try process.run()
                // Never strand application quit behind an Automation permission dialog.
                let deadline = Date().addingTimeInterval(8)
                while process.isRunning && Date() < deadline { Thread.sleep(forTimeInterval: 0.05) }
                if process.isRunning { process.terminate() }
                process.waitUntilExit()
                if process.terminationStatus == 0 { lastWritten[media] = percent }
                else {
                    let message = String(decoding: errorPipe.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
                    if message.contains("-1743") {
                        commentsDenied = true
                        report("To save progress in Finder comments, allow Player in System Settings → Privacy & Security → Automation.")
                    } else { report("Could not save the Finder comment. Playback progress is still saved in Player.") }
                }
            } catch { report("Finder comments: \(error.localizedDescription)") }
        }
    }

    func flush(completion: @escaping () -> Void) {
        queue.async { RunLoop.main.perform(inModes: [.default, .modalPanel, .eventTracking], block: completion) }
    }
    private func report(_ message: String) { DispatchQueue.main.async { self.onError?(message) } }
}
