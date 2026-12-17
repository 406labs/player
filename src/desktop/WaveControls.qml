import QtQuick

// Navigation and snapping controls shared by the sync drawers.
Row {
    id: controls
    required property WaveTimeline timeline
    property alias snap: snapping.checked
    property bool narrow: false
    property bool sections: true
    property bool options: true
    SyncButton {
        visible: controls.sections
        symbol: "earlier"; Accessible.name: qsTr("Earlier section"); enabled: controls.timeline.origin > 0
        onClicked: controls.timeline.pan(-.75 * controls.timeline.span)
    }
    SyncButton {
        visible: controls.sections
        symbol: "later"; Accessible.name: qsTr("Later section")
        enabled: controls.timeline.origin + controls.timeline.span < playback.duration
        onClicked: controls.timeline.pan(.75 * controls.timeline.span)
    }
    SyncButton {
        visible: controls.options
        symbol: "target"; text: controls.narrow ? "" : qsTr("Center on cursor"); Accessible.name: qsTr("Center on cursor")
        onClicked: { controls.timeline.follow = true; controls.timeline.center(playback.position) }
    }
    SettingsCheck {
        id: follow
        visible: controls.options
        width: controls.narrow ? 68 : 105; anchors.verticalCenter: parent.verticalCenter
        text: controls.narrow ? qsTr("Follow") : qsTr("Follow cursor")
        // Toggling by hand would break a plain binding.
        Binding { target: follow; property: "checked"; value: controls.timeline.follow }
        onToggled: {
            controls.timeline.follow = checked
            if (checked) controls.timeline.center(playback.position)
        }
    }
    SettingsCheck {
        id: snapping; width: 56; checked: true; text: qsTr("Snap")
        visible: controls.options
        anchors.verticalCenter: parent.verticalCenter
    }
}
