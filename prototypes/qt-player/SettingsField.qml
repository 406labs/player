import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: field
    width: parent.width; height: 20
    padding: 2; leftPadding: 5; font.pixelSize: 13
    color: ui.text; selectionColor: ui.accent; selectedTextColor: ui.accentInk
    placeholderTextColor: ui.muted
    background: Rectangle {
        color: ui.field; radius: 3
        border.color: field.activeFocus ? ui.accent : ui.border
    }
}
