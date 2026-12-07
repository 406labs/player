import AppKit
import Darwin
import PlayerPresentation

/// AppKit receives inactive-window hover events but cannot publish its cursor to WindowServer.
/// Resolve this undocumented compatibility hook dynamically, and enable it only over PiP resize targets.
/// If macOS removes it, ordinary focused resizing remains available.
enum PictureInPictureBackgroundCursor {
    private typealias Connection = @convention(c) () -> Int32
    private typealias SetProperty = @convention(c) (Int32, Int32, CFString, CFTypeRef) -> Int32
    private struct API {
        let library: UnsafeMutableRawPointer
        let connection: Connection
        let set: SetProperty
    }
    private static let api: API? = {
        guard let library = dlopen("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics", RTLD_LAZY) else { return nil }
        guard let connection = dlsym(library, "CGSMainConnectionID"),
              let set = dlsym(library, "CGSSetConnectionProperty") else {
            dlclose(library); return nil
        }
        return API(library: library, connection: unsafeBitCast(connection, to: Connection.self),
                   set: unsafeBitCast(set, to: SetProperty.self))
    }()
    private static let key = "SetsCursorInBackground" as CFString
    private(set) static var isEnabled = false

    static func enable() {
        // Hidden smoke tests must never change the user's actual pointer.
        guard !CommandLine.arguments.contains("--headless"), !isEnabled, let api else { return }
        let connection = api.connection()
        isEnabled = api.set(connection, connection, key, kCFBooleanTrue) == 0
    }

    static func restore() {
        guard isEnabled, let api else { return }
        let connection = api.connection()
        if api.set(connection, connection, key, kCFBooleanFalse) == 0 { isEnabled = false }
    }
}
