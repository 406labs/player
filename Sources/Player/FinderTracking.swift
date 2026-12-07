import Foundation
import os
import PlayerCore
import PlayerPresentation

final class FinderTracking {
    private let queue = DispatchQueue(label: "player.finder", qos: .utility)
    private var lastWritten: [URL: Int] = [:]
    private var commentsDenied = false
    private var commentError: String?
    private let logger = Logger(subsystem: "com.406labs.player", category: "FinderTracking")
    private let settingsLock = NSLock()
    private var tagsEnabled = false
    private var commentsEnabled = false
    private var tagColor: FinderTagColor = .blue
    private let makeCommentProcess: (URL, URL, Int) -> Process
    private let commentTimeout: TimeInterval
    var onError: ((String) -> Void)?
    var onErrorResolved: ((String) -> Void)?

    init(commentTimeout: TimeInterval = 8,
         makeCommentProcess: @escaping (URL, URL, Int) -> Process = { script, media, percent in
             let process = Process()
             process.executableURL = URL(fileURLWithPath: "/usr/bin/osascript")
             process.arguments = [script.path, media.path, "\(percent)%"]
             return process
         }) {
        self.commentTimeout = commentTimeout
        self.makeCommentProcess = makeCommentProcess
    }

    /// Update immediately so queued work honors newly disabled integrations.
    func configure(tags: Bool, comments: Bool, color: FinderTagColor = .blue) -> (tags: Bool, comments: Bool) {
        let enabled = settingsLock.withLock {
            let enabled = (tags: tags && (!tagsEnabled || color != tagColor), comments: comments && !commentsEnabled)
            tagsEnabled = tags; commentsEnabled = comments; tagColor = color
            return enabled
        }
        if enabled.comments {
            queue.async { [self] in commentsDenied = false; lastWritten.removeAll() }
        }
        if !comments { queue.async { [self] in resolveCommentError() } }
        return enabled
    }

    func markOpened(_ media: URL) {
        queue.async { [self] in
            guard let color = settingsLock.withLock({ tagsEnabled ? tagColor : nil }) else { return }
            do {
                try FinderTags.markLastSeen(media, color: color)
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
            let process = makeCommentProcess(script, media, percent)
            let errorPipe = Pipe(); process.standardError = errorPipe
            process.standardOutput = FileHandle.nullDevice
            do {
                try process.run()
                // Never strand application quit behind an Automation permission dialog.
                let deadline = Date().addingTimeInterval(commentTimeout)
                while process.isRunning && Date() < deadline { Thread.sleep(forTimeInterval: 0.05) }
                let timedOut = process.isRunning
                if timedOut { process.terminate() }
                process.waitUntilExit()
                if process.terminationStatus == 0 && !timedOut {
                    lastWritten[media] = percent
                    resolveCommentError()
                }
                else {
                    let message = String(decoding: errorPipe.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
                    logger.error("Finder comment write failed: status=\(process.terminationStatus), timeout=\(timedOut), details=\(message, privacy: .private)")
                    if message.contains("-1743") {
                        commentsDenied = true
                        reportCommentError("To save progress in Finder comments, allow Player in System Settings → Privacy & Security → Automation.")
                    } else { reportCommentError("Could not save the Finder comment. Playback progress is still saved in Player.") }
                }
            } catch {
                logger.error("Could not start Finder comment writer: \(error.localizedDescription, privacy: .private)")
                reportCommentError("Finder comments: \(error.localizedDescription)")
            }
        }
    }

    func flush(completion: @escaping () -> Void) {
        queue.async { RunLoop.main.perform(inModes: [.default, .modalPanel, .eventTracking], block: completion) }
    }
    private func reportCommentError(_ message: String) {
        commentError = message
        report(message)
    }
    private func resolveCommentError() {
        guard let message = commentError else { return }
        commentError = nil
        DispatchQueue.main.async { self.onErrorResolved?(message) }
    }
    private func report(_ message: String) { DispatchQueue.main.async { self.onError?(message) } }
}
