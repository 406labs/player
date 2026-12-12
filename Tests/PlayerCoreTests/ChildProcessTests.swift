import Foundation
import Testing
@testable import PlayerCore

struct ChildProcessTests {
    /// Helpers such as ffmpeg are started from dispatch queues; stopping one must end it promptly
    /// on Linux too, where SIGTERM never reaches such a child.
    @Test func aChildStartedFromADispatchQueueStopsQuickly() async throws {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/bin/sh")
        process.arguments = ["-c", Self.ignoringTerm + "exec sleep 30"]
        try await withCheckedThrowingContinuation { (done: CheckedContinuation<Void, Error>) in
            DispatchQueue(label: "player.tests.child-process", qos: .userInitiated).async {
                do { try process.run(); done.resume() } catch { done.resume(throwing: error) }
            }
        }
        let started = Date()
        ChildProcess.stop(process)
        while alive(process.processIdentifier) && Date().timeIntervalSince(started) < 20 {
            try await Task.sleep(nanoseconds: 20_000_000)
        }
        #expect(!alive(process.processIdentifier))
        #expect(Date().timeIntervalSince(started) < 10)
    }

    /// On Linux the child ignores SIGTERM, as one started from a dispatch queue does in the app,
    /// so only a SIGKILL stops it in time. macOS stops children with SIGTERM.
    #if os(Linux)
    static let ignoringTerm = "trap '' TERM; "
    #else
    static let ignoringTerm = ""
    #endif

    /// Whether the process still executes. `Process.isRunning` is not used: in the shared test binary
    /// GLib may reap the child first, so Foundation never hears that it ended.
    private func alive(_ pid: Int32) -> Bool {
        #if os(Linux)
        guard let status = try? String(contentsOfFile: "/proc/\(pid)/status", encoding: .utf8) else { return false }
        return !status.contains("State:\tZ")
        #else
        return kill(pid, 0) == 0
        #endif
    }

    @Test func stoppingAFinishedProcessDoesNothing() throws {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/bin/sh")
        process.arguments = ["-c", "exit 0"]
        try process.run()
        process.waitUntilExit()
        ChildProcess.stop(process)
        #expect(process.terminationStatus == 0)
    }
}
