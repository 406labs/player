import QtQuick
import QtQuick.Controls.Basic

Button {
    id: button
    property string symbol: ""
    property bool primary: false
    property bool selected: false
    // Without a frame of its own, for a button inside a field.
    property bool plain: false
    readonly property color ink: primary ? ui.accentInk : selected ? ui.accent : plain ? ui.muted : ui.text
    implicitWidth: Math.max(28, label.implicitWidth + (text ? 18 : 0))
    implicitHeight: 28
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : .4
    background: Rectangle {
        radius: 7
        color: button.primary ? ui.accent : button.down ? ui.track :
               button.selected ? Qt.rgba(ui.accent.r, ui.accent.g, ui.accent.b, .13) : button.hovered ? ui.field : button.plain ? "transparent" : ui.surface(.025)
        border.color: button.visualFocus ? ui.text : button.selected ? ui.accent :
                      button.primary || button.plain ? "transparent" : ui.track
    }
    contentItem: Item {
        Row {
            id: label
            anchors.centerIn: parent
            spacing: 7
            Glyph {
                anchors.verticalCenter: parent.verticalCenter
                width: 14; height: 14
                visible: !!symbol; symbol: button.symbol; ink: button.ink
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: !!text; text: button.text; color: button.ink
                font.pixelSize: 12; font.weight: Font.DemiBold
            }
        }
    }
}
