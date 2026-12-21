import QtQuick
import QtQuick.Controls.Basic

// A row of the player's menus: a glyph, the command and its keys.
MenuItem {
    id: command
    required property string glyph
    property string keys: ""
    readonly property bool active: enabled && (highlighted || down)
    horizontalPadding: 9; verticalPadding: 5
    hoverEnabled: true
    opacity: enabled ? 1 : .45
    background: Rectangle {
        radius: 6
        color: command.active ? ui.accent : "transparent"
    }
    contentItem: Item {
        implicitHeight: Math.max(18, caption.implicitHeight)
        Glyph {
            width: 17; height: 17; anchors.verticalCenter: parent.verticalCenter
            visible: !command.checkable || command.checked
            symbol: command.glyph; ink: command.active ? ui.accentInk : ui.text
        }
        Text {
            id: caption
            x: 26; width: hint.x - x - (hint.text ? 10 : 0)
            anchors.verticalCenter: parent.verticalCenter
            text: command.text; textFormat: Text.PlainText; wrapMode: Text.Wrap
            font.pixelSize: 13; font.weight: Font.Medium
            color: command.active ? ui.accentInk : ui.text
        }
        Text {
            id: hint
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: command.keys; font.pixelSize: 12
            color: command.active ? ui.accentInk : ui.muted
        }
    }
}
