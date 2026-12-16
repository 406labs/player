import QtQuick

Column {
    id: page
    spacing: 20
    property string audio: prefs.trackSummary(true)
    property string subs: prefs.trackSummary(false)

    SettingsText { title: true; text: qsTr("General") }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Audio and video") }
        SettingsCheck {
            objectName: "rememberVolume"
            text: qsTr("Remember volume between launches")
            checked: prefs.rememberVolume; onToggled: prefs.rememberVolume = checked
        }
        Rectangle { width: parent.width; height: 1; color: ui.border }
        SettingsChoice {
            objectName: "completionChoice"
            label: qsTr("When a file finishes")
            readonly property var options: ["ask", "always", "history", "never"]
            model: [qsTr("Ask every time"), qsTr("Always load next"), qsTr("Return to history"), qsTr("Never load next")]
            currentIndex: Math.max(0, options.indexOf(playback.policy))
            onChosen: index => playback.policy = options[index]
        }
        SettingsText {
            secondary: true
            text: qsTr("The next file comes from the same folder and resumes from its saved position. Playback stops at the end of the folder.")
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
        objectName: "resetSettings"; text: qsTr("Restore all playback defaults")
        onClicked: { prefs.resetPlayback(); segments.reset(); page.audio = page.subs = "" }
    }
}
