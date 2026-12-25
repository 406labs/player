import QtQuick
import QtQuick.Controls.Basic

Item {
    id: row
    required property string label
    required property string field
    property bool controller: false
    // Snaps the handle to each step and marks the steps on the track.
    property bool stepped: false
    property alias from: slider.from
    property alias to: slider.to
    property alias step: slider.stepSize
    property string unit: " pt"
    property int factor: 1
    // Replaces the number at zero, for settings that zero turns off.
    property string zeroText
    width: parent.width; height: 20
    opacity: enabled ? 1 : .5
    SettingsText { width: 148; anchors.verticalCenter: parent.verticalCenter; text: row.label }
    Slider {
        id: slider
        objectName: row.field + "Slider"
        Accessible.name: row.label
        Accessible.description: row.zeroText ? readout.text : ""
        x: row.controller ? 146 : 158
        width: parent.width - x - 68; height: 20; padding: 0
        stepSize: 1
        snapMode: row.stepped ? Slider.SnapAlways : Slider.NoSnap
        value: row.controller ? ui.layout[row.field] : prefs[row.field]
        onMoved: {
            if (row.controller) ui.change(row.field, value)
            else prefs[row.field] = value
        }
        background: Rectangle {
            x: 5; y: 8.5; width: slider.width - 10; height: 3; radius: 1.5; color: ui.track
            Rectangle { width: parent.width * slider.visualPosition; height: 3; radius: 1.5; color: ui.accent }
            Repeater {
                model: row.controller || row.stepped ? Math.floor((slider.to - slider.from) / slider.stepSize) + 1 : 0
                Rectangle {
                    required property int index
                    x: index * parent.width / Math.max(1, Math.floor((slider.to - slider.from) / slider.stepSize))
                    y: 5; width: 1; height: 3; color: ui.muted
                }
            }
        }
        handle: Rectangle {
            x: slider.visualPosition * (slider.width - width); y: 5
            width: 10; height: 10; radius: 5; color: ui.accent
            border.color: slider.visualFocus ? ui.ink : "transparent"
        }
    }
    SettingsText {
        id: readout
        objectName: row.field + "Value"
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        width: 64; horizontalAlignment: Text.AlignRight
        readonly property real shown: Math.round(slider.value * row.factor * 10) / 10
        text: row.zeroText && shown === 0 ? row.zeroText : shown + row.unit
    }
}
