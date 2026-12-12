import QtQuick
import QtQuick.Controls.Basic

Button {
    id: button
    required property string symbol
    required property string label
    property bool selected: false
    Accessible.name: label
    ToolTip.visible: hovered && label.length > 0
    ToolTip.text: label
    ToolTip.delay: 500
    implicitHeight: 32
    implicitWidth: 32
    padding: Math.round((width - (width > 32 ? 23 : 20)) / 2)
    focusPolicy: Qt.TabFocus
    background: Rectangle {
        radius: 8
        color: button.down ? "#43555d" : button.hovered ? "#34454b" : button.selected ? "#29373d" : "transparent"
        border.color: button.visualFocus ? "#a8d4e0" : "transparent"
    }
    contentItem: Glyph {
        symbol: button.symbol
        opacity: button.enabled ? 1 : 0.36
    }
}
