import QtQuick
import QtQuick.Controls.Basic

Item {
    id: row
    required property string label
    required property string field
    property bool controller: false
    property bool stepped: false
    // Marks each step on the track, and the handle only stops at a mark.
    readonly property bool marked: controller || stepped
    // The last step is shorter when the range isn't a whole number of steps.
    readonly property int steps: marked ? Math.ceil((slider.to - slider.from) / slider.stepSize) : 0
    function markAt(index: int): real { return Math.min(slider.to, slider.from + index * slider.stepSize) }
    function save(value) {
        if (controller) ui.change(field, value)
        else prefs[field] = value
    }
    // Qt's own keys add a whole step to any value, which misses the marks after a shorter step
    // or from a saved value between two of them.
    function stepWithKey(event, direction) {
        event.accepted = marked
        if (!marked) return
        const at = (slider.value - slider.from) / slider.stepSize
        const next = markAt(Math.max(0, direction > 0 ? Math.floor(at) + 1 : Math.ceil(at) - 1))
        if (next !== slider.value) save(next)
    }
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
        snapMode: row.marked ? Slider.SnapAlways : Slider.NoSnap
        value: row.controller ? ui.layout[row.field] : prefs[row.field]
        onMoved: row.save(value)
        Keys.onLeftPressed: event => row.stepWithKey(event, -1)
        Keys.onRightPressed: event => row.stepWithKey(event, 1)
        background: Rectangle {
            x: 5; y: 8.5; width: slider.width - 10; height: 3; radius: 1.5; color: ui.track
            Rectangle { width: parent.width * slider.visualPosition; height: 3; radius: 1.5; color: ui.accent }
            Repeater {
                model: row.marked ? row.steps + 1 : 0
                Rectangle {
                    required property int index
                    x: (row.markAt(index) - slider.from) / Math.max(1, slider.to - slider.from) * parent.width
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
