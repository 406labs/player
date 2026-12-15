import QtQuick

Column {
    id: page
    spacing: 20
    property string audio: prefs.trackSummary(true)
    property string subs: prefs.trackSummary(false)
    function refreshDefaults() {
        defaultPlayer.refresh()
        defaultAudioPlayer.refresh()
    }
    Component.onCompleted: refreshDefaults()
    Connections {
        target: Qt.application
        function onStateChanged() {
            // Windows sends the user to Settings to choose the actual associations.
            if (Qt.application.state === Qt.ApplicationActive) page.refreshDefaults()
        }
    }
    SettingsText { title: true; text: qsTr("Playback") }
    component DefaultRow: Column {
        id: row
        required property bool forAudio
        readonly property var controller: forAudio ? defaultAudioPlayer : defaultPlayer
        readonly property string formats: forAudio ? qsTr("MP3, M4A, FLAC, OGG and WAV") : qsTr("MP4, MKV, MOV, WebM and AVI")
        width: parent.width; spacing: 6
        Item {
            width: parent.width; height: Math.max(defaultStatus.height, makeDefault.height)
            SettingsText {
                id: defaultStatus
                objectName: row.forAudio ? "defaultAudioPlayerStatus" : "defaultPlayerStatus"
                width: parent.width - makeDefault.width - 12
                anchors.verticalCenter: parent.verticalCenter
                heading: true
                text: row.forAudio ? qsTr("Default audio player: %1").arg(row.controller.status)
                                   : qsTr("Default video player: %1").arg(row.controller.status)
            }
            SettingsButton {
                id: makeDefault
                objectName: row.forAudio ? "makeAudioDefault" : "makeDefault"
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Make default")
                Accessible.name: row.forAudio ? qsTr("Make Player the default audio player")
                                              : qsTr("Make Player the default video player")
                enabled: row.controller.canChange
                onClicked: row.controller.makeDefault()
            }
        }
        SettingsText {
            secondary: true
            text: Qt.platform.os === "windows"
                ? qsTr("Choose Player for %1 in Windows Settings.").arg(row.formats)
                : qsTr("Open %1 files in Player.").arg(row.formats)
        }
    }
    SettingsCard {
        DefaultRow { forAudio: false }
        Rectangle { width: parent.width; height: 1; color: ui.border }
        DefaultRow { forAudio: true }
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
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Intros and outros") }
        SettingsCheck {
            objectName: "autoIntro"; text: qsTr("Automatically skip intros")
            checked: segments.autoIntro; onToggled: segments.autoIntro = checked
        }
        SettingsCheck {
            objectName: "autoOutro"; text: qsTr("Automatically skip outros")
            checked: segments.autoOutro; onToggled: segments.autoOutro = checked
        }
        SettingsText { secondary: true; text: qsTr("Skip detected intros and outros. Seek back to watch a skipped segment.") }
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
            text: segments.limit ? qsTr("Save fingerprints to recognize intros and outros. Least recently used data is removed when the cache is full.")
                                 : qsTr("Fingerprints aren’t saved. Detection still works with nearby episodes.")
        }
    }
    SettingsButton {
        objectName: "resetSettings"; text: qsTr("Restore playback defaults")
        onClicked: { prefs.resetPlayback(); segments.reset(); page.audio = page.subs = "" }
    }
}
