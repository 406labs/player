import AppKit
import PlayerPresentation

@MainActor
func pictureInPictureResizeChecks(_ panel: NSPanel) -> [String: Bool] {
    guard let content = panel.contentView else { return ["resizeContentAvailable": false] }
    let savedFrame = panel.frame
    defer { panel.setFrame(savedFrame, display: true) }
    // Leave room above the test window; AppKit keeps visible windows below the menu bar.
    if let screen = panel.screen?.visibleFrame {
        panel.setFrameOrigin(NSPoint(x: screen.midX - savedFrame.width / 2, y: screen.midY - savedFrame.height / 2))
    }
    let original = panel.frame
    var checks: [String: Bool] = [:]
    panel.resignKey()
    checks["resizeTestUsesUnfocusedPiP"] = !panel.isKeyWindow
    let w = original.width, h = original.height
    let ratio = panel.contentAspectRatio.width / panel.contentAspectRatio.height
    let targets: [(String, NSPoint, NSPoint)] = [
        ("left", NSPoint(x: 8, y: h / 2), NSPoint(x: -80, y: 0)),
        ("right", NSPoint(x: w - 8, y: h / 2), NSPoint(x: 80, y: 0)),
        ("bottom", NSPoint(x: w / 2, y: 8), NSPoint(x: 0, y: -80 / ratio)),
        ("top", NSPoint(x: w / 2, y: h - 8), NSPoint(x: 0, y: 80 / ratio)),
        ("bottomLeft", NSPoint(x: 18, y: 18), NSPoint(x: -80, y: -80 / ratio)),
        ("bottomRight", NSPoint(x: w - 18, y: 18), NSPoint(x: 80, y: -80 / ratio)),
        ("topLeft", NSPoint(x: 18, y: h - 18), NSPoint(x: -80, y: 80 / ratio)),
        ("topRight", NSPoint(x: w - 18, y: h - 18), NSPoint(x: 80, y: 80 / ratio))
    ]
    func hit(_ point: NSPoint) -> NSView? { content.hitTest(content.convert(point, to: content.superview)) }
    func isResize(_ view: NSView?) -> Bool { view?.identifier?.rawValue == "pip.resize" }
    func event(_ type: NSEvent.EventType, screenPoint: NSPoint) -> NSEvent {
        NSEvent.mouseEvent(with: type, location: panel.convertPoint(fromScreen: screenPoint), modifierFlags: [],
                          timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: panel.windowNumber,
                          context: nil, eventNumber: 0, clickCount: 1, pressure: type == .leftMouseUp ? 0 : 1)!
    }
    for (name, point, delta) in targets {
        panel.setFrame(original, display: true)
        content.layoutSubtreeIfNeeded()
        guard let target = hit(point), isResize(target) else { checks["resizeTarget-\(name)"] = false; continue }
        let start = panel.convertPoint(toScreen: content.convert(point, to: nil))
        let end = NSPoint(x: start.x + delta.x, y: start.y + delta.y)
        checks["resizeAcceptsFirstClick-\(name)"] = target.acceptsFirstMouse(for: event(.leftMouseDown, screenPoint: start))
        target.updateTrackingAreas()
        checks["resizeTracksUnfocusedHover-\(name)"] = target.trackingAreas.contains {
            $0.options.contains(.activeAlways) && $0.options.contains(.mouseMoved)
        }
        NSCursor.arrow.set()
        target.mouseMoved(with: event(.mouseMoved, screenPoint: start))
        let insetCursor = NSCursor.current.image.tiffRepresentation
        checks["resizeSelectsCursorWithoutKeyWindow-\(name)"] = insetCursor != NSCursor.arrow.image.tiffRepresentation
        if #available(macOS 15.0, *) {
            let positions: [String: NSCursor.FrameResizePosition] = ["left": .left, "right": .right, "top": .top, "bottom": .bottom,
                "topLeft": .topLeft, "topRight": .topRight, "bottomLeft": .bottomLeft, "bottomRight": .bottomRight]
            checks["resizeUsesWindowCursor-\(name)"] = insetCursor
                == NSCursor.frameResize(position: positions[name]!, directions: .all).image.tiffRepresentation
        }
        let edgePoint = NSPoint(x: delta.x < 0 ? 1 : delta.x > 0 ? w - 1 : w / 2,
                               y: delta.y < 0 ? 1 : delta.y > 0 ? h - 1 : h / 2)
        let edgeScreen = panel.convertPoint(toScreen: content.convert(edgePoint, to: nil))
        target.mouseMoved(with: event(.mouseMoved, screenPoint: edgeScreen))
        checks["resizeCursorMatchesEdgeAndInset-\(name)"] = NSCursor.current.image.tiffRepresentation == insetCursor
        target.mouseDown(with: event(.leftMouseDown, screenPoint: start))
        target.mouseDragged(with: event(.leftMouseDragged, screenPoint: end))
        let resized = panel.frame
        checks["resizeDrag-\(name)"] = abs(resized.width - min(w + 80, panel.contentMaxSize.width)) < 1
            && abs(resized.height - resized.width / ratio) <= 1
        // The edge opposite the pointer stays fixed; side drags grow around the other axis's center.
        let anchorX = delta.x < 0 ? resized.maxX - original.maxX
            : delta.x > 0 ? resized.minX - original.minX : resized.midX - original.midX
        let anchorY = delta.y < 0 ? resized.maxY - original.maxY
            : delta.y > 0 ? resized.minY - original.minY : resized.midY - original.midY
        checks["resizeAnchor-\(name)"] = abs(anchorX) < 1 && abs(anchorY) < 1
        // Continue the same gesture after the window has moved to catch coordinate drift.
        target.mouseDragged(with: event(.leftMouseDragged, screenPoint: end))
        checks["resizeStable-\(name)"] = panel.frame == resized
        target.mouseUp(with: event(.leftMouseUp, screenPoint: end))
    }
    panel.setFrame(original, display: true)
    if let target = hit(NSPoint(x: w - 18, y: 18)), isResize(target) {
        let start = panel.convertPoint(toScreen: NSPoint(x: w - 18, y: 18))
        target.mouseDown(with: event(.leftMouseDown, screenPoint: start))
        for (name, delta, expected) in [("maximum", CGFloat(10000), panel.contentMaxSize.width),
                                      ("minimum", CGFloat(-10000), panel.contentMinSize.width)] {
            let end = NSPoint(x: start.x + delta, y: start.y - delta / ratio)
            target.mouseDragged(with: event(.leftMouseDragged, screenPoint: end))
            checks["resizeLimit-\(name)"] = abs(panel.frame.width - expected) < 1
                && abs(panel.frame.height - panel.frame.width / ratio) <= 1
            if checks["resizeLimit-\(name)"] == false {
                print("PiP resize \(name): frame=\(panel.frame), expected width=\(expected), ratio=\(ratio)")
            }
        }
        target.mouseUp(with: event(.leftMouseUp, screenPoint: start))
    } else { checks["resizeLimitsAvailable"] = false }
    panel.setFrame(original, display: true)
    checks["resizeLeavesVideoDraggable"] = hit(NSPoint(x: w / 2, y: h / 2)) is VideoView
    if let target = hit(NSPoint(x: 8, y: h / 2)) {
        target.mouseMoved(with: event(.mouseMoved, screenPoint: panel.convertPoint(toScreen: NSPoint(x: w / 2, y: h / 2))))
        checks["resizeCursorClearsOverVideo"] = NSCursor.current == NSCursor.arrow
    }
    checks["resizeLeavesControlsClickable"] = [NSPoint(x: 38, y: h - 24), NSPoint(x: w - 38, y: h - 24),
                                               NSPoint(x: w / 2, y: 24)].allSatisfy { point in
        let target = hit(point)
        return target != nil && !isResize(target) && !(target is VideoView)
    }
    return checks
}
