import QtQuick
import QtQuick.Controls.Basic

ItemDelegate {
    id: line
    required property string timestamp
    required property string jumpLabel
    required property bool current
    property bool selected: false
    signal jumpRequested()
    padding: 11
    height: Math.max(caption.height, jump.height) + 2 * padding
    Accessible.name: timestamp + " " + text
    background: Rectangle {
        radius: 8
        color: line.current ? Qt.rgba(ui.accent.r, ui.accent.g, ui.accent.b, .14)
                            : line.hovered ? ui.field : ui.surface(.025)
        border.color: line.selected || line.visualFocus ? ui.surface(.6) : "transparent"
    }
    contentItem: Item {
        Column {
            id: caption
            width: parent.width - jump.width - 10; spacing: 5
            Row {
                spacing: 6
                SettingsText {
                    objectName: "cueTimestamp"
                    width: implicitWidth; font.pixelSize: 12
                    font.family: Qt.platform.os === "osx" ? "Menlo" : Qt.platform.os === "windows" ? "Consolas" : "monospace"
                    text: line.timestamp
                    color: line.current ? ui.accent : ui.muted
                }
                Glyph { visible: line.current; width: 15; height: 15; symbol: "volume"; ink: ui.accent }
                SettingsText { visible: line.current; width: implicitWidth; font.pixelSize: 12; text: qsTr("Now"); color: ui.accent }
            }
            SettingsText { objectName: "cueDialogue"; text: line.text; lineHeight: 18 }
        }
        SyncButton {
            id: jump; anchors.right: parent.right; symbol: "play"
            Accessible.name: line.jumpLabel
            onClicked: line.jumpRequested()
        }
    }
}
