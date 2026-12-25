import QtQuick
import QtQuick.Controls.Basic

Column {
    id: progress
    required property string status
    required property real fraction
    property string detail: ""
    signal cancelled()
    width: parent.width
    spacing: 8
    Item {
        width: parent.width
        height: Math.max(label.implicitHeight, cancel.height)
        SettingsText {
            id: label
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - cancel.width - 10
            heading: true
            text: progress.status + (progress.fraction < 0 ? "" : "  " + Math.floor(progress.fraction * 100) + "%")
        }
        SettingsButton {
            id: cancel
            objectName: progress.objectName + "Cancel"
            height: 26
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: qsTr("Cancel")
            onClicked: progress.cancelled()
        }
    }
    ProgressBar {
        width: parent.width
        from: 0; to: 1
        value: Math.max(0, progress.fraction)
        indeterminate: progress.fraction < 0
        palette.highlight: ui.accent
        palette.mid: ui.track
        Accessible.name: progress.status
    }
    SettingsText { objectName: progress.objectName + "Detail"; visible: !!text; secondary: true; text: progress.detail }
}
