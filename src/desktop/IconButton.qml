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
    padding: Math.round((width - (width * .66)) / 2)
    focusPolicy: Qt.TabFocus
    background: Rectangle {
        radius: 8
        color: button.down ? ui.track : button.hovered ? ui.border : button.selected ? ui.field : "transparent"
        border.color: button.visualFocus ? ui.accent : "transparent"
    }
    contentItem: Glyph {
        symbol: button.symbol
        ink: ui.ink
        opacity: button.enabled || (button.parent && !button.parent.enabled) ? 1 : 0.36
    }
}
