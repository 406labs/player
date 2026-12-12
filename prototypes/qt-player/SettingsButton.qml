import QtQuick
import QtQuick.Controls.Basic

Button {
    id: button
    property bool primary: false
    horizontalPadding: 8
    verticalPadding: 0
    implicitWidth: implicitContentWidth + 16
    implicitHeight: 20
    opacity: enabled ? 1 : .45
    background: Rectangle {
        radius: 5
        color: button.primary ? ui.accent : button.down ? ui.track : button.hovered ? ui.surface(.34) : ui.button
        border.color: button.visualFocus ? ui.accent : ui.border
    }
    contentItem: Text {
        font.pixelSize: 13; text: button.text
        color: button.primary ? ui.accentInk : ui.text
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
    }
}
