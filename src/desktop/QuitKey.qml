import QtQuick

// Quits Player, whatever is open. Qt keeps a window's shortcuts from working behind a panel, a question or a
// menu, and in a second window, but not one of the whole application. On macOS the menu bar takes the key first.
Shortcut {
    sequence: "Ctrl+Q"
    context: Qt.ApplicationShortcut
    autoRepeat: false
    onActivated: Qt.quit()
}
