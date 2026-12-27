import QtQuick

SettingsCard {
    id: defaults
    required property bool forAudio
    readonly property string formats: forAudio ? qsTr("MP3, M4A, FLAC, OGG and WAV") : qsTr("MP4, MKV, MOV, WebM and AVI")
    readonly property var controller: forAudio ? defaultAudioPlayer : defaultPlayer
    Component.onCompleted: controller.refresh()
    Connections {
        target: Qt.application
        function onStateChanged() {
            // Windows sends the user to Settings to choose the actual associations.
            if (Qt.application.state === Qt.ApplicationActive) defaults.controller.refresh()
        }
    }
    spacing: 6
    Item {
        width: parent.width; height: Math.max(defaultStatus.height, makeDefault.height)
        SettingsText {
            id: defaultStatus
            objectName: defaults.forAudio ? "defaultAudioPlayerStatus" : "defaultPlayerStatus"
            width: parent.width - makeDefault.width - 12
            anchors.verticalCenter: parent.verticalCenter
            heading: true
            text: defaults.forAudio
                ? qsTr("Default audio player: %1").arg(defaults.controller.status)
                : qsTr("Default video player: %1").arg(defaults.controller.status)
        }
        SettingsButton {
            id: makeDefault
            objectName: defaults.forAudio ? "makeAudioDefault" : "makeDefault"
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Make default")
            Accessible.name: defaults.forAudio
                ? qsTr("Make Player the default audio player")
                : qsTr("Make Player the default video player")
            enabled: defaults.controller.canChange
            onClicked: defaults.controller.makeDefault()
        }
    }
    SettingsText {
        visible: defaults.Window.height >= 480
        secondary: true
        text: Qt.platform.os === "windows"
            ? qsTr("Choose Player for %1 in Windows Settings.").arg(defaults.formats)
            : qsTr("Open %1 files in Player.").arg(defaults.formats)
    }
}
