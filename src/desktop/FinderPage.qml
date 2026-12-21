import QtQuick

Column {
    // On Linux the same options write the freedesktop tags and comment that Dolphin shows.
    readonly property bool mac: Qt.platform.os === "osx"
    spacing: 20
    SettingsText { title: true; text: mac ? qsTr("Finder") : qsTr("File manager") }
    SettingsCard {
        spacing: 18
        Column {
            width: parent.width; spacing: 7
            SettingsText { heading: true; text: qsTr("File metadata"); bottomPadding: 5 }
            SettingsCheck {
                enabled: finderTracking.supported
                text: qsTr("Tag the last file played in each folder")
                checked: finderTracking.tags
                onToggled: finderTracking.tags = checked
            }
            SettingsText { secondary: true; text: qsTr("Moves the last-seen tag to the file you open, keeping your other tags.") }
            SettingsChoice {
                visible: mac
                label: qsTr("Tag color"); enabled: finderTracking.supported && finderTracking.tags
                model: [qsTr("None"),qsTr("Gray"),qsTr("Green"),qsTr("Purple"),qsTr("Blue"),qsTr("Yellow"),qsTr("Red"),qsTr("Orange")]
                currentIndex: finderTracking.color
                onChosen: index => finderTracking.color = index
            }
            SettingsText { visible: mac; secondary: true; text: qsTr("Applies to the current file and files you open next.") }
        }
        Rectangle { width: parent.width; height: 1; color: ui.border }
        Column {
            width: parent.width; spacing: 8
            SettingsCheck {
                enabled: finderTracking.supported
                checked: finderTracking.comments
                text: mac ? qsTr("Save watch progress in Finder comments") : qsTr("Save watch progress in file comments")
                onToggled: finderTracking.comments = checked
            }
            SettingsText { secondary: true; text: qsTr("Adds the watched percentage to the file’s comment, keeping your other notes.") }
            SettingsText { visible: mac; secondary: true; text: qsTr("Requires permission to control Finder.") }
            SettingsText {
                visible: mac
                linkColor: ui.accent; textFormat: Text.StyledText
                text: qsTr("<a href='automation'>Open Automation Settings…</a>")
                onLinkActivated: Qt.openUrlExternally("x-apple.systempreferences:com.apple.preference.security?Privacy_Automation")
            }
        }
    }
    SettingsText { visible: text.length > 0; text: finderTracking.warning }
    SettingsText {
        secondary: true
        text: qsTr("Turning these off leaves existing tags and comments in place. Player still remembers your playback position and subtitle timing.")
    }
}
