import AppKit
import Observation
import PlayerPresentation

@Observable
final class SettingsTabFocus {
    var showsKeyboardFocus = false
}

final class SettingsWindow: NSWindow {
    let tabFocus = SettingsTabFocus()

    override func resignKey() {
        super.resignKey()
        tabFocus.showsKeyboardFocus = false
    }

    override func sendEvent(_ event: NSEvent) {
        if handleEscape(event) { return }
        switch event.type {
        case .leftMouseDown, .rightMouseDown, .otherMouseDown:
            tabFocus.showsKeyboardFocus = false
        case .keyDown where [.tab, .backTab, .leftArrow, .rightArrow, .upArrow, .downArrow].contains(event.specialKey):
            tabFocus.showsKeyboardFocus = true
        default:
            break
        }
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
