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
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Clips") }
        SettingsSlider {
            label: qsTr("Last seconds"); field: "clipSeconds"
            from: 5; to: 120; step: 5; unit: qsTr(" s")
        }
        SettingsText {
            secondary: true
            text: qsTr("Export Last Seconds opens the clip editor on this much of the file, ending at the playhead.")
        }
    }
    SettingsButton {
        objectName: "resetSettings"; text: qsTr("Restore all playback defaults")
        onClicked: { prefs.resetPlayback(); segments.reset(); page.audio = page.subs = "" }
    }
}
