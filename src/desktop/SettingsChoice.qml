import QtQuick
import QtQuick.Controls.Basic

Item {
    id: row
    required property string label
    // What the choice is for, for screen readers. Shown by whoever uses this.
    property string description
    readonly property real implicitLabelWidth: caption.implicitWidth
    property alias labelText: caption
    property real labelWidth: implicitLabelWidth
    property bool stacked: false
    readonly property real inputTop: stacked ? caption.implicitHeight + 6 : 0
    property alias model: combo.model
    property alias currentIndex: combo.currentIndex
    property alias displayText: combo.displayText
    // What can't be chosen, each with a name and a reason. It's listed under the choices.
    property var refused: []
    signal chosen(int index)
    width: parent.width; height: inputTop + 20
    SettingsText { id: caption; width: row.labelWidth; y: row.stacked ? 0 : (row.height - height) / 2; text: row.label }
    ComboBox {
        id: combo
        objectName: row.objectName + "Input"
        x: row.stacked ? 0 : caption.width + 8; y: row.inputTop
        width: Math.max(0, row.width - x); height: row.height - y
        Accessible.name: row.label
        Accessible.description: row.description
        font.pixelSize: 13; font.weight: Font.Medium
        opacity: enabled ? 1 : .45
        hoverEnabled: true
        leftPadding: 8; rightPadding: 24; verticalPadding: 0
        onActivated: index => row.chosen(index)
        background: Rectangle {
            radius: 5
            color: combo.down ? ui.track : combo.hovered ? ui.surface(ui.dark ? .32 : .04) : ui.button
            border.color: combo.visualFocus || combo.down ? ui.accent : ui.border
        }
        contentItem: Text {
            text: combo.displayText; color: ui.text; font: combo.font
            textFormat: Text.PlainText; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
        }
        indicator: Rectangle {
            x: combo.width - 18; anchors.verticalCenter: parent.verticalCenter
            width: 16; height: 16; radius: 4; color: ui.accent
            Glyph { anchors.fill: parent; symbol: "arrows"; ink: ui.accentInk }
        }
        delegate: ItemDelegate {
            id: option
            required property int index
            required property string modelData
            readonly property bool selected: index === combo.currentIndex
            width: ListView.view.width; height: menu.rowHeight
            leftPadding: 25; rightPadding: 10; verticalPadding: 0
            text: modelData
            Accessible.checked: selected
            highlighted: index === combo.highlightedIndex
            hoverEnabled: true
            background: Rectangle {
                radius: 5
                color: option.highlighted ? ui.accent : "transparent"
            }
            Glyph {
                visible: option.selected
                x: 5; anchors.verticalCenter: parent.verticalCenter
                width: 15; height: 15; symbol: "tick"
                ink: option.highlighted ? ui.accentInk : ui.text
            }
            contentItem: Text {
                text: option.text; font: combo.font; textFormat: Text.PlainText
                color: option.highlighted ? ui.accentInk : ui.text
                verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
            }
        }
        popup: Popup {
            id: menu
            readonly property int rowHeight: 24
            // As wide as the longest choice, within the window.
            readonly property real wanted: Math.max(0, ...Array.from(combo.model || [], text => metrics.advanceWidth(text)),
                ...row.refused.map(item => metrics.advanceWidth(item.name + item.reason) + 20)) + 48
            readonly property real refusedHeight: row.refused.length ? row.refused.length * rowHeight + 9 : 0
            FontMetrics { id: metrics; font: combo.font }
            y: combo.height + 4; width: Math.max(combo.width, Math.min(wanted, combo.Window.width - 2 * margins))
            padding: 4; margins: 6
            height: Math.min(Math.min(8 * rowHeight, combo.count * rowHeight + refusedHeight) + 2 * padding,
                             Math.max(0, combo.Window.height - 2 * margins))
            background: Rectangle {
                radius: 8; color: ui.dark ? ui.surface(.085) : ui.button
                border.color: ui.track
            }
            contentItem: ListView {
                clip: true
                model: menu.visible ? combo.delegateModel : null
                currentIndex: combo.highlightedIndex
                highlightMoveDuration: 0
                boundsBehavior: Flickable.StopAtBounds
                footer: Item {
                    width: ListView.view.width; height: menu.refusedHeight
                    visible: height > 0
                    Rectangle { x: 6; y: 4; width: parent.width - 12; height: 1; color: ui.track }
                    Column {
                        y: 9; width: parent.width
                        Repeater {
                            model: row.refused
                            Item {
                                id: refusal
                                required property var modelData
                                width: parent.width; height: menu.rowHeight
                                Accessible.role: Accessible.StaticText
                                Accessible.name: modelData.name + ". " + modelData.reason
                                Text {
                                    x: 25; anchors.verticalCenter: parent.verticalCenter
                                    width: Math.max(0, why.x - x - 12)
                                    text: refusal.modelData.name; font: combo.font; textFormat: Text.PlainText
                                    color: ui.muted; elide: Text.ElideRight
                                }
                                Text {
                                    id: why
                                    x: parent.width - width - 10; anchors.verticalCenter: parent.verticalCenter
                                    text: refusal.modelData.reason; font.pixelSize: 12; color: ui.muted; textFormat: Text.PlainText
                                }
                            }
                        }
                    }
                }
                ScrollBar.vertical: ScrollBar { width: 6 }
            }
        }
    }
}
