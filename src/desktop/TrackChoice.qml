import QtQuick

// Whether new files start with the last audio or subtitle track chosen, and which one that was.
Column {
    id: choice
    required property bool forAudio
    readonly property bool remembers: forAudio ? prefs.rememberAudioChoice : prefs.rememberSubtitleChoice
    property string last: prefs.trackSummary(forAudio)
    function refresh() { last = prefs.trackSummary(forAudio) }
    width: parent.width; spacing: 12
    SettingsCheck {
        objectName: choice.forAudio ? "rememberAudioChoice" : "rememberSubtitleChoice"
        text: choice.forAudio ? qsTr("Remember my choice for new files") : qsTr("Remember my choice for new files, including Off")
        checked: choice.remembers
        onToggled: {
            if (choice.forAudio) prefs.rememberAudioChoice = checked
            else prefs.rememberSubtitleChoice = checked
        }
    }
    SettingsText {
        secondary: true
        text: choice.forAudio
            ? qsTr("Player remembers the language and type of the audio track you choose. Each file’s saved choice takes priority.")
            : qsTr("Each file’s saved choice takes priority.")
    }
    Item {
        width: parent.width; height: Math.max(summary.height, clear.height)
        SettingsText {
            id: summary
            objectName: choice.forAudio ? "lastAudioChoice" : "lastSubtitleChoice"
            width: parent.width - clear.width - 10
            anchors.verticalCenter: parent.verticalCenter
            text: !choice.last ? qsTr("Last choice: File default")
                : choice.remembers ? qsTr("Last choice: %1").arg(choice.last)
                                   : qsTr("Last choice: %1 (not in use)").arg(choice.last)
        }
        SettingsButton {
            id: clear
            objectName: choice.forAudio ? "clearAudioChoice" : "clearSubtitleChoice"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: qsTr("Clear")
            Accessible.name: choice.forAudio ? qsTr("Clear the last audio choice") : qsTr("Clear the last subtitle choice")
            enabled: choice.last.length > 0
            onClicked: { prefs.clearTrackChoice(choice.forAudio); choice.refresh() }
        }
    }
    SettingsText {
        visible: choice.forAudio
        secondary: true; font.pixelSize: 10
        text: qsTr("Tracks without a language tag cannot be matched across files.")
    }
}
