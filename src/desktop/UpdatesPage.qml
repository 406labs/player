import QtQuick
import QtQuick.Controls.Basic

Column {
    id: page
    spacing: 20
    readonly property bool checking: updater.phase === "checking"
    readonly property bool downloading: updater.phase === "downloading"
    readonly property bool installing: updater.phase === "installing"
    readonly property bool ready: updater.phase === "ready"
    readonly property bool offered: updater.phase === "available"
    readonly property bool manual: updater.phase === "manual"

    OnDemand {
        id: whatsNew
        WhatsNew {
            objectName: "settingsWhatsNew"
            parent: Overlay.overlay
        }
    }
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
                visible: !page.manual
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
            SettingsButton {
                objectName: "showWhatsNew"
                height: 28
                text: updater.notes.length ? qsTr("What’s New in %1").arg(updater.available) : qsTr("What’s New")
                onClicked: {
                    // Versions the update would bring come first, then the ones this copy ships with.
                    whatsNew.load().releases = updater.notes.map(note => Object.assign({upcoming: true}, note)).concat(releaseNotes)
                    whatsNew.open()
                }
            }
        }
    }
    SettingsCard {
        visible: !page.manual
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
            text: qsTr("Player checks GitHub at launch and every hour while open. You choose when to download and restart. Your media and playback history stay on this device.")
        }
    }
    SettingsCard {
        id: menuCard
        property bool failed: false
        objectName: "appMenuCard"
        visible: appMenu.available || appMenu.leftover
        SettingsText { heading: true; text: qsTr("App menu") }
        SettingsText {
            secondary: true
            text: menuCard.failed ? qsTr("Couldn’t change the app menu. Check that your home folder is writable.")
                : appMenu.leftover ? qsTr("Your app menu still opens the AppImage you added earlier. Remove it to open the installed version.")
                : appMenu.installed ? qsTr("Player is in your app menu. If you move the AppImage, open it once to update the menu.")
                : qsTr("Add Player to your app menu to open it like any other app and choose it for your files.")
        }
        SettingsButton {
            objectName: "changeAppMenu"
            height: 28
            readonly property bool removes: appMenu.installed || appMenu.leftover
            text: removes ? qsTr("Remove from menu") : qsTr("Add to menu")
            onClicked: menuCard.failed = !(removes ? appMenu.remove() : appMenu.install())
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
