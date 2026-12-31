import QtQuick

Column {
    spacing: 20
    SettingsText { title: true; text: qsTr("Video") }
    DefaultPlayerCard { forAudio: false }
    SettingsCard {
        CompletionChoice { forAudio: false }
        Rectangle { width: parent.width; height: 1; color: ui.border }
        Column {
            width: parent.width; spacing: 6
            SettingsCheck {
                objectName: "keyContinues"
                text: qsTr("Continue the last video with the Play/Pause key")
                checked: prefs.keyContinues; onToggled: prefs.keyContinues = checked
            }
            SettingsText {
                secondary: true
                text: qsTr("Only when Player was the last app to play media.")
            }
        }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Video rendering") }
        SettingsChoice {
            objectName: "renderingChoice"
            label: qsTr("Rendering quality")
            model: [qsTr("Automatic"), qsTr("Efficient"), qsTr("High Quality")]
            currentIndex: prefs.quality
            onChosen: index => prefs.quality = index
        }
        SettingsText {
            secondary: true
            text: [qsTr("Uses High Quality when plugged in and Efficient on battery. Switches automatically when the power source changes."),
                   qsTr("Uses less processing power. Enlarged video may look slightly softer."),
                   qsTr("Keeps more detail when resizing video, with higher CPU and GPU usage.")][prefs.quality]
        }
        SettingsText {
            objectName: "renderingStatus"
            secondary: true; font.pixelSize: 10
            text: prefs.softwareVideo
                ? qsTr("Software rendering uses Efficient. Your selection will apply when GPU rendering is available.")
                : qsTr("Applies immediately, including during playback.")
        }
        SettingsCheck {
            objectName: "rememberAspect"
            text: qsTr("Remember aspect ratio for each video")
            checked: prefs.rememberAspect; onToggled: prefs.rememberAspect = checked
        }
        SettingsCheck {
            objectName: "timelinePreviews"
            text: qsTr("Show timeline thumbnails on hover")
            checked: prefs.previews; onToggled: prefs.previews = checked
        }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Screenshots and clips") }
        SettingsText {
            objectName: "screenshotFolder"
            secondary: true
            text: qsTr("Save screenshots to %1").arg(prefs.screenshotFolder)
        }
        Flow {
            width: parent.width; spacing: 8
            SettingsButton {
                text: qsTr("Choose folder…")
                onClicked: prefs.chooseScreenshotFolder()
            }
            SettingsButton {
                objectName: "resetScreenshotFolder"
                text: qsTr("Use default")
                enabled: prefs.customScreenshotFolder
                onClicked: prefs.screenshotFolder = ""
            }
        }
        Rectangle { width: parent.width; height: 1; color: ui.border }
        SettingsText {
            objectName: "clipFolder"
            secondary: true
            text: qsTr("Save clips from the Export clip menu to %1").arg(prefs.clipFolder)
        }
        Flow {
            width: parent.width; spacing: 8
            SettingsButton {
                text: qsTr("Choose folder…")
                onClicked: prefs.chooseClipFolder()
            }
            SettingsButton {
                objectName: "resetClipFolder"
                text: qsTr("Use default")
                enabled: prefs.customClipFolder
                onClicked: prefs.clipFolder = ""
            }
        }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Skippable segments") }
        SettingsCheck {
            objectName: "autoIntro"; text: qsTr("Automatically skip intros")
            checked: segments.autoIntro; onToggled: segments.autoIntro = checked
        }
        SettingsCheck {
            objectName: "autoBreak"; text: qsTr("Automatically skip breaks")
            checked: segments.autoBreak; onToggled: segments.autoBreak = checked
        }
        SettingsCheck {
            objectName: "autoOutro"; text: qsTr("Automatically skip outros")
            checked: segments.autoOutro; onToggled: segments.autoOutro = checked
        }
        SettingsText { secondary: true; text: qsTr("Breaks repeat in the middle of episodes, like the cards around ads. Short or uncertain intros and outros only get a button. Seek back to watch a skipped segment.") }
        Rectangle { width: parent.width; height: 1; color: ui.border }
        SettingsChoice {
            label: qsTr("Fingerprint storage limit")
            readonly property var budgets: [0,25,50,100,250,500,1000]
            model: budgets.map(n => n ? n + " MB" : qsTr("Don’t save"))
            currentIndex: budgets.indexOf(segments.limit)
            onChosen: index => segments.limit = budgets[index]
        }
        Item {
            width: parent.width; height: 20
            SettingsText { secondary: true; text: qsTr("Used: %1").arg(segments.used) }
            SettingsButton { anchors.right: parent.right; text: qsTr("Clear stored fingerprints"); onClicked: segments.clear() }
        }
        SettingsText {
            secondary: true
            text: segments.limit ? qsTr("Save fingerprints to recognize skippable segments. Least recently used data is removed when the cache is full.")
                                 : qsTr("Fingerprints aren’t saved. Detection still works with nearby episodes.")
        }
    }
    RestoreDefaults {
        objectName: "restoreVideo"
        text: qsTr("Restore video defaults")
        note: qsTr("Resets every option on this tab, including skippable segments. Up to 100 MB of stored fingerprints are kept.")
        onRestored: { prefs.restoreVideo(); segments.reset() }
    }
}
