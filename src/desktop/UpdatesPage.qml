import QtQuick

Column {
    id: page
    spacing: 20
    readonly property bool checking: updater.phase === "checking"
    readonly property bool downloading: updater.phase === "downloading"
    readonly property bool installing: updater.phase === "installing"
    readonly property bool ready: updater.phase === "ready"
    readonly property bool offered: updater.phase === "available"

    SettingsText { title: true; text: qsTr("Updates") }
    SettingsCard {
        spacing: 14
        Row {
            spacing: 10
            Rectangle {
                width: 36; height: 36; radius: 9; color: ui.accent
                Glyph { anchors.centerIn: parent; width: 18; height: 18; symbol: "play"; ink: ui.accentInk }
            }
            Column {
                spacing: 3
                SettingsText { heading: true; width: implicitWidth; text: "Player" }
                SettingsText { objectName: "aboutVersion"; secondary: true; width: implicitWidth; text: qsTr("Version %1").arg(updater.version) }
            }
        }
        Rectangle { height: 1; width: parent.width; color: ui.border }
        SettingsText {
            objectName: "updateStatus"
            visible: text.length > 0
            text: page.ready && clips.running ? qsTr("Finish exporting your clip before restarting.") : updater.status
            heading: updater.phase === "error"
            color: heading ? (ui.dark ? "#ff827a" : "#b42321") : ui.text
        }
        Rectangle {
            width: parent.width; height: 5; radius: 3; color: ui.track
            visible: page.downloading
            Rectangle { width: parent.width * updater.progress; height: 5; radius: 3; color: ui.accent }
        }
        Flow {
            width: parent.width; spacing: 8
            SettingsButton {
                objectName: "checkUpdates"
                primary: true; height: 28
                enabled: !page.installing && !page.downloading && !page.checking && !(page.ready && clips.running)
                text: page.ready ? qsTr("Install and Restart") : page.offered ? qsTr("Download Update")
                    : page.checking ? qsTr("Checking…") : page.downloading ? qsTr("Downloading %1%").arg(Math.floor(updater.progress * 100))
                    : page.installing ? qsTr("Installing…") : qsTr("Check for Updates")
                onClicked: {
                    if (page.ready) updater.install()
                    else if (page.offered) updater.downloadUpdate()
                    else updater.check()
                }
            }
            SettingsButton {
                height: 28
                visible: page.checking || page.downloading || page.ready
                text: page.ready ? qsTr("Discard Download") : qsTr("Cancel")
                onClicked: updater.cancel()
            }
        }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Update channel") }
        SettingsSegments {
            label: qsTr("Update channel")
            enabled: !page.installing && !page.downloading && !page.ready
            options: [qsTr("Stable"), qsTr("Beta")]
            current: updater.beta ? 1 : 0
            onChosen: index => updater.beta = index === 1
        }
        SettingsText {
            secondary: true
            text: updater.beta ? qsTr("Get early previews and stable releases. Previews may have bugs.")
                : qsTr("Receive stable releases only. Switching channels keeps your installed version until a newer release is available.")
        }
        Rectangle { width: parent.width; height: 1; color: ui.border }
        SettingsCheck {
            objectName: "automaticUpdates"
            text: qsTr("Automatically check for updates")
            checked: updater.automatic
            onToggled: updater.automatic = checked
        }
        SettingsText {
            secondary: true
            text: qsTr("Player checks GitHub once a day. You choose when to download and restart. Your media and playback history stay on this device.")
        }
    }
    SettingsCard {
        objectName: "windowsIntegration"
        visible: windowsIntegration.supported
        SettingsText { heading: true; text: qsTr("Start menu and Open with") }
        SettingsText {
            secondary: true
            text: windowsIntegration.registered
                ? qsTr("Player is in the Start menu and in Open with for video and audio files. It stays registered after updates.")
                : qsTr("Add Player to the Start menu and to Open with for video and audio files. Your default apps don’t change.")
        }
        SettingsText {
            visible: text.length > 0
            heading: true
            text: windowsIntegration.error
            color: ui.dark ? "#ff827a" : "#b42321"
        }
        SettingsButton {
            objectName: "windowsIntegrationButton"
            height: 28
            text: windowsIntegration.registered ? qsTr("Remove from Start Menu and Open With") : qsTr("Add to Start Menu and Open With")
            onClicked: windowsIntegration.registered ? windowsIntegration.remove() : windowsIntegration.install()
        }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("About Player") }
        SettingsText { text: qsTr("Developed by 406 Labs and contributors.") }
        SettingsText {
            secondary: true
            text: qsTr("Built with Qt, mpv, FFmpeg and Chromaprint. Subtitle search and TV information provided by OpenSubtitles and TVmaze.")
        }
        Flow {
            width: parent.width; spacing: 8
            SettingsButton {
                height: 28; text: qsTr("Project on GitHub")
                onClicked: Qt.openUrlExternally("https://github.com/406labs/player")
            }
            SettingsButton {
                height: 28; text: "GPL-3.0-or-later"
                onClicked: Qt.openUrlExternally("https://github.com/406labs/player/blob/main/LICENSE")
            }
        }
    }
}
