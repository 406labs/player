import QtQml

// How this platform writes the keys in menus and in the shortcut list.
QtObject {
    readonly property bool mac: Qt.platform.os === "osx"
    readonly property string primary: mac ? "⌘ " : "Ctrl+"
    readonly property string alt: mac ? "⌥ " : "Alt+"
    readonly property string shift: mac ? "⇧ " : "Shift+"
    readonly property string altShift: mac ? shift + alt : alt + shift
    readonly property string resetSpeedKeys: alt + (mac ? "⌫" : qsTr("Backspace"))
    readonly property string primaryShift: mac ? shift + primary : primary + shift
    readonly property string primaryAlt: mac ? alt + primary : primary + alt
}
