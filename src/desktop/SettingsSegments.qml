import QtQuick
import QtQuick.Controls.Basic

Row {
    id: row
    required property var options
    required property int current
    required property string label
    signal chosen(int index)
    function focusCurrent() { segments.itemAt(current)?.forceActiveFocus(Qt.TabFocusReason) }
    Repeater {
        id: segments
        model: row.options
        Button {
            id: segment
            required property string modelData
            required property int index
            objectName: "segment" + modelData
            property bool active: row.current === index
            text: modelData; height: 28
            width: Math.max(64, implicitContentWidth + 32)
            Accessible.name: row.label + " " + modelData
            Accessible.checked: active
            onClicked: row.chosen(index)
            background: Rectangle {
                color: segment.active ? ui.accent : segment.hovered ? ui.track : ui.field
                border.color: segment.visualFocus ? ui.ink : ui.surface(.18)
                radius: 7
                Repeater {
                    model: [segment.index > 0, segment.index + 1 < row.options.length]
                    Rectangle {
                        required property int index
                        required property bool modelData
                        visible: modelData
                        x: index ? parent.width - width : 0; width: 7; height: parent.height
                        color: parent.color
                        Rectangle { width: parent.width; height: 1; color: parent.parent.border.color }
                        Rectangle { y: parent.height - 1; width: parent.width; height: 1; color: parent.parent.border.color }
                        Rectangle { visible: !index; width: 1; height: parent.height; color: parent.parent.border.color }
                    }
                }
            }
            contentItem: Text {
                text: segment.text; font.pixelSize: 13; color: segment.active ? ui.accentInk : ui.text
                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            }
        }
    }
}
