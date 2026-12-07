import AppKit
import PlayerPresentation

final class SettingsWindow: NSWindow {
    override func sendEvent(_ event: NSEvent) {
        if handleEscape(event) { return }
        super.sendEvent(event)
    }

    @discardableResult
    func handleEscape(_ event: NSEvent) -> Bool {
        guard event.type == .keyDown, event.keyCode == 53, event.window === self,
              event.modifierFlags.intersection([.command, .control, .option, .shift]).isEmpty,
              attachedSheet == nil else { return false }
        performClose(nil)
        return true
    }
}
