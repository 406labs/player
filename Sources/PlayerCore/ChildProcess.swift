import Foundation

/// Stops helper processes such as ffmpeg the same way on every platform.
public enum ChildProcess {
    /// Ends `process` if it is still running. On Linux a child started from a dispatch queue inherits
    /// that thread's blocked signals, so SIGTERM never arrives; SIGKILL cannot be blocked.
    public static func stop(_ process: Process) {
        guard process.isRunning else { return }
        #if os(Linux)
        kill(process.processIdentifier, SIGKILL)
        #else
        process.terminate()
        #endif
    }
}
