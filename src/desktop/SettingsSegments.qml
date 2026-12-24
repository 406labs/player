import QtQuick
import QtQuick.Controls.Basic

Row {
    id: row
    required property var options
    required property int current
    required property string label
    property bool compact: false
    property var descriptions: []
    property int hoveredIndex: -1
    property int focusedIndex: -1
    readonly property int preview: hoveredIndex >= 0 ? hoveredIndex : focusedIndex >= 0 ? focusedIndex : current
    // Fade the joined buttons together so their overlapping edges stay even.
    layer.enabled: !enabled
    opacity: enabled ? 1 : .45
    signal chosen(int index)
    Repeater {
        id: buttons
        model: row.options
        Button {
            id: segment
            required property string modelData
            required property int index
            objectName: "segment" + modelData
            property bool active: row.current === index
            text: modelData; height: 28
            width: row.compact ? Math.max(48, implicitContentWidth + 12) : Math.max(64, implicitContentWidth + 32)
            Accessible.name: row.label + " " + modelData
            Accessible.checked: active
            Accessible.description: row.descriptions[index] || ""
            onHoveredChanged: {
                if (hovered) row.hoveredIndex = index
                else if (row.hoveredIndex === index) row.hoveredIndex = -1
            }
            onVisualFocusChanged: {
                if (visualFocus) {
                    row.hoveredIndex = -1
                    row.focusedIndex = index
                } else if (row.focusedIndex === index) row.focusedIndex = -1
            }
            Keys.onPressed: event => {
                if (!row.descriptions.length) return
                if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                    const step = event.key === Qt.Key_Left ? -1 : 1
                    buttons.itemAt((index + step + buttons.count) % buttons.count).forceActiveFocus(Qt.TabFocusReason)
                    event.accepted = true
                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    row.chosen(index)
                    event.accepted = true
                }
            }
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
