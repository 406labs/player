import AppKit
import PlayerPresentation

/// Opt-in integration test: real pointer events, another foreground application, and the system cursor.
/// NSCursor.current only reports this app's requested cursor, even when WindowServer ignores it.
@MainActor
func pictureInPicturePointerChecks(_ panel: NSPanel) async -> [String: Bool] {
    guard CGPreflightPostEventAccess(),
          let otherApp = NSWorkspace.shared.runningApplications.first(where: { $0.bundleIdentifier == "com.apple.finder" }),
          let screen = panel.screen else { return ["systemCursorTestAvailable": false] }
    let savedFrame = panel.frame, savedPointer = NSEvent.mouseLocation
    let savedApp = NSWorkspace.shared.frontmostApplication
    func settle() async { try? await Task.sleep(nanoseconds: 250_000_000) }
    func pointer(_ point: NSPoint, type: CGEventType = .mouseMoved) {
        let location = CGPoint(x: point.x, y: (NSScreen.screens.first?.frame.height ?? 0) - point.y)
        CGEvent(mouseEventSource: nil, mouseType: type, mouseCursorPosition: location, mouseButton: .left)?.post(tap: .cghidEventTap)
    }
    func systemCursor() -> Data? { NSCursor.currentSystem?.image.tiffRepresentation }
    defer {
        PictureInPictureBackgroundCursor.restore()
        panel.setFrame(savedFrame, display: true)
        pointer(savedPointer)
        savedApp?.activate(options: [])
    }
    panel.setFrameOrigin(NSPoint(x: screen.visibleFrame.midX - panel.frame.width / 2,
                                y: screen.visibleFrame.midY - panel.frame.height / 2))
    let frame = panel.frame
    let center = NSPoint(x: frame.midX, y: frame.midY)
    let targets: [(String, NSPoint)] = [
        ("left", NSPoint(x: frame.minX + 8, y: frame.midY)),
        ("right", NSPoint(x: frame.maxX - 8, y: frame.midY)),
        ("top", NSPoint(x: frame.midX, y: frame.maxY - 8)),
        ("bottom", NSPoint(x: frame.midX, y: frame.minY + 8)),
        ("topLeft", NSPoint(x: frame.minX + 18, y: frame.maxY - 18)),
        ("topRight", NSPoint(x: frame.maxX - 18, y: frame.maxY - 18)),
        ("bottomLeft", NSPoint(x: frame.minX + 18, y: frame.minY + 18)),
        ("bottomRight", NSPoint(x: frame.maxX - 18, y: frame.minY + 18))
    ]
    var checks: [String: Bool] = [:], focusedCursors: [String: Data] = [:]
    NSApp.activate(ignoringOtherApps: true); panel.makeKeyAndOrderFront(nil)
    pointer(center); await settle()
    let arrow = systemCursor()
    for (name, point) in targets {
        pointer(point); await settle()
        focusedCursors[name] = systemCursor()
        checks["systemCursorFocused-\(name)"] = NSApp.isActive && focusedCursors[name] != nil && focusedCursors[name] != arrow
    }
    pointer(center); await settle()
    otherApp.activate(options: [])
    await settle()
    checks["systemCursorTestUsesAnotherApp"] = !NSApp.isActive && !panel.isKeyWindow
    for (name, point) in targets {
        pointer(point); await settle()
        let observed = systemCursor()
        checks["systemCursorInactive-\(name)"] = !NSApp.isActive && !panel.isKeyWindow
            && observed != nil && observed == focusedCursors[name]
        if let directory = ProcessInfo.processInfo.environment["PLAYER_UI_SCREENSHOT_DIR"],
           let data = observed, let bitmap = NSBitmapImageRep(data: data),
           let png = bitmap.representation(using: .png, properties: [:]) {
            try? FileManager.default.createDirectory(atPath: directory, withIntermediateDirectories: true)
            try? png.write(to: URL(fileURLWithPath: directory).appendingPathComponent("pip-inactive-cursor-\(name).png"))
        }
    }
    // Exercise a real first-click drag while the app remains inactive.
    let start = NSPoint(x: frame.maxX - 18, y: frame.minY + 18)
    let end = NSPoint(x: start.x + 64, y: start.y - 36)
    pointer(start); await settle()
    pointer(start, type: .leftMouseDown); await settle()
    pointer(end, type: .leftMouseDragged); await settle()
    pointer(end, type: .leftMouseUp); await settle()
    // A nonactivating panel can acquire AppKit's active/key status during a click while Finder stays foreground.
    checks["systemPointerResizesFromInactivePiP"] = abs(panel.frame.width - frame.width - 64) <= 1
    checks["resizeKeepsForegroundApp"] = NSWorkspace.shared.frontmostApplication?.processIdentifier == otherApp.processIdentifier
    if checks["systemPointerResizesFromInactivePiP"] == false || checks["resizeKeepsForegroundApp"] == false {
        print("PiP pointer drag: before=\(frame), after=\(panel.frame), active=\(NSApp.isActive), frontmost=\(NSWorkspace.shared.frontmostApplication?.bundleIdentifier ?? "none")")
    }
    pointer(NSPoint(x: panel.frame.midX, y: panel.frame.midY)); await settle()
    checks["backgroundCursorReleasedOverVideo"] = !PictureInPictureBackgroundCursor.isEnabled
    pointer(NSPoint(x: panel.frame.minX + 8, y: panel.frame.midY)); await settle()
    pointer(NSPoint(x: panel.frame.minX - 40, y: panel.frame.midY)); await settle()
    checks["backgroundCursorReleasedOutsidePiP"] = !PictureInPictureBackgroundCursor.isEnabled
    return checks
}
