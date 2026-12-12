import QtQuick

Column {
    id: page
    spacing: 20
    property string audio: prefs.trackSummary(true)
    property string subs: prefs.trackSummary(false)
    SettingsText { title: true; text: qsTr("Playback") }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Video rendering") }
        SettingsChoice {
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
        SettingsText { secondary: true; font.pixelSize: 10; text: qsTr("Applies immediately, including during playback.") }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Playback behavior") }
        SettingsCheck {
            objectName: "rememberVolume"
            text: qsTr("Remember volume between launches")
            checked: prefs.rememberVolume; onToggled: prefs.rememberVolume = checked
        }
        component Rule: Item {
            height: 9; width: parent.width
            Rectangle { y: 4; width: parent.width; height: 1; color: ui.border }
        }
        Rule {}
        SettingsText { heading: true; text: qsTr("Playing the next file") }
        SettingsText {
            secondary: true
            text: qsTr("Choose what happens when playback finishes. The next file comes from the same folder and resumes from its saved position. Playback stops at the end of the folder.")
        }
        SettingsChoice {
            label: qsTr("When a file finishes")
            readonly property var options: ["ask", "always", "history", "never"]
            model: [qsTr("Ask every time"), qsTr("Always load next"), qsTr("Return to history"), qsTr("Never load next")]
            currentIndex: Math.max(0, options.indexOf(playback.policy))
            onChosen: index => playback.policy = options[index]
        }
        Rule {}
        SettingsCheck {
            objectName: "timelinePreviews"
            text: qsTr("Show timeline thumbnails on hover")
            checked: prefs.previews; onToggled: prefs.previews = checked
        }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Audio and subtitle choices") }
        SettingsCheck {
            objectName: "rememberTrackChoices"
            text: qsTr("Remember choices for new files")
            checked: prefs.rememberTrackChoices; onToggled: prefs.rememberTrackChoices = checked
        }
        SettingsText {
            secondary: true
            text: qsTr("Choosing an audio or subtitle track remembers its language and type for other files, including the next episode. Subtitles Off is remembered too. Each file’s saved choices take priority. Files without a matching track use their defaults.")
        }
        SettingsText { text: qsTr("Audio: %1").arg(page.audio || qsTr("File default")) }
        SettingsText { text: qsTr("Subtitles: %1").arg(page.subs || qsTr("File default")) }
        SettingsText { secondary: true; font.pixelSize: 10; text: qsTr("Tracks without a language tag cannot be matched across files.") }
        SettingsButton {
            text: qsTr("Clear remembered choices")
            enabled: page.audio.length > 0 || page.subs.length > 0
            onClicked: { prefs.clearTrackChoices(); page.audio = page.subs = "" }
        }
    }
    SettingsButton {
        objectName: "resetSettings"; text: qsTr("Restore playback defaults")
        onClicked: { prefs.resetPlayback(); page.audio = page.subs = "" }
    }
}
