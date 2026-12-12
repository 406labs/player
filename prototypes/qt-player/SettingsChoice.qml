import QtQuick
import QtQuick.Controls.Basic

Item {
    id: row
    required property string label
    property alias model: combo.model
    property alias currentIndex: combo.currentIndex
    signal chosen(int index)
    width: parent.width; height: 20
    SettingsText { id: caption; width: implicitWidth; anchors.verticalCenter: parent.verticalCenter; text: row.label }
    ComboBox {
        id: combo
        x: caption.width + 8; width: row.width - x; height: 20
        Accessible.name: row.label
        font.pixelSize: 13
        leftPadding: 8; rightPadding: 24; verticalPadding: 0
        onActivated: index => row.chosen(index)
        palette.window: ui.panel; palette.base: ui.panel; palette.text: ui.text
        palette.buttonText: ui.text; palette.windowText: ui.text
        palette.highlight: ui.accent; palette.highlightedText: ui.accentInk
        background: Rectangle { radius: 5; color: ui.button; border.color: combo.visualFocus ? ui.accent : ui.border }
        contentItem: Text {
            text: combo.displayText; color: ui.text; font: combo.font
            verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
        }
        indicator: Rectangle {
            x: combo.width - 18; y: 2; width: 16; height: 16; radius: 4; color: ui.accent
            Glyph { anchors.fill: parent; symbol: "arrows"; ink: ui.accentInk }
        }
    }
}
