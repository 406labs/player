import QtQuick
import QtQuick.Controls.Basic

// A small white-on-black button over the picture, like Skip Intro.
Button {
    id: pill
    property string symbol
    // Reached with Tab only, so a click leaves the keys with the player.
    focusPolicy: Qt.TabFocus
    onVisibleChanged: if (!visible) focus = false
    height: 32; horizontalPadding: text ? 12 : 8; verticalPadding: 0
    background: Rectangle {
        radius: 8; color: pill.down ? "#eb000000" : "#cc000000"
        border.color: pill.visualFocus ? "white" : pill.hovered ? "#80ffffff" : "#40ffffff"
    }
    contentItem: Row {
        spacing: 7
        Glyph {
            anchors.verticalCenter: parent.verticalCenter
            width: pill.text ? 18 : 14; height: width; symbol: pill.symbol; ink: "white"
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter; visible: !!pill.text
            text: pill.text; color: "white"; font.pixelSize: 12; font.weight: Font.DemiBold
        }
    }
}
