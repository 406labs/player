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
    Rectangle { width: parent.width; height: 1; color: ui.border }
    SettingsChoice {
        objectName: defaults.forAudio ? "audioCompletionChoice" : "videoCompletionChoice"
        label: defaults.forAudio ? qsTr("When a track finishes") : qsTr("When a video finishes")
        readonly property var options: ["ask", "always", "history", "never"]
        model: [qsTr("Ask every time"), qsTr("Always load next"), qsTr("Return to history"), qsTr("Never load next")]
        currentIndex: Math.max(0, options.indexOf(defaults.forAudio ? playback.audioPolicy : playback.videoPolicy))
        onChosen: index => {
            if (defaults.forAudio) playback.audioPolicy = options[index]
            else playback.videoPolicy = options[index]
        }
    }
    SettingsText {
        visible: defaults.Window.height >= 480
        secondary: true
        text: defaults.forAudio ? qsTr("Only audio tracks in this folder play next.")
                                : qsTr("Only videos in this folder play next.")
    }
}
