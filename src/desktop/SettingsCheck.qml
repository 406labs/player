import QtQuick
import QtQuick.Controls.Basic

CheckBox {
    id: check
    width: parent.width
    padding: 0; spacing: 5
    implicitHeight: Math.max(16, contentItem.lineCount * 16)
    opacity: enabled ? 1 : .62
    indicator: Rectangle {
        implicitWidth: 14; implicitHeight: 14
        y: 1; radius: 3
        color: check.checked ? ui.accent : ui.button
        border.color: check.visualFocus ? ui.ink : ui.border
        Glyph { anchors.fill: parent; visible: check.checked; symbol: "tick"; ink: ui.accentInk }
    }
    contentItem: Text {
        leftPadding: 19; text: check.text; color: ui.text
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.Wrap; font.pixelSize: 13
    }
}
