import AppKit
import PlayerPresentation

final class PlayerWindow: NSWindow {
    override func sendEvent(_ event: NSEvent) {
        if handleTitlebarDoubleClick(event) { return }
        super.sendEvent(event)
    }

    @discardableResult
    func handleTitlebarDoubleClick(_ event: NSEvent) -> Bool {
        guard event.type == .leftMouseDown, event.clickCount == 2,
              event.window === self, attachedSheet == nil,
              !styleMask.contains(.fullScreen) else { return false }
        let point = event.locationInWindow
        guard NSRect(origin: .zero, size: frame.size).contains(point),
              point.y >= contentLayoutRect.maxY else { return false }

        // Leave traffic lights and any interactive title-bar controls alone.
        var hit = contentView?.superview?.hitTest(point)
        while let view = hit {
            if let control = view as? NSControl {
                guard let label = control as? NSTextField,
                      !label.isEditable && !label.isSelectable else { return false }
            }
            hit = view.superview
        }
        zoom(nil)
        return true
    }
}
