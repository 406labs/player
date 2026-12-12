import QtQuick

Column {
    id: integration
    required property int page
    signal styling()
    width: parent.width
    spacing: page === 5 ? 14 : 20
    SettingsText { title: true; text: ["Finder", "OpenSubtitles", "TVmaze"][integration.page - 4] }
    component Option: Column {
        required property string label
        required property string detail
        width: parent.width; spacing: 6
        SettingsCheck { enabled: false; text: parent.label }
        SettingsText { secondary: true; text: parent.detail }
    }
    component Rule: Rectangle { width: parent.width; height: 1; color: ui.border }

    Column {
        width: parent.width; spacing: 20; visible: integration.page === 4
        SettingsCard {
            spacing: 18
            Column {
                width: parent.width; spacing: 7
                SettingsText { heading: true; text: qsTr("File metadata"); bottomPadding: 5 }
                Option {
                    label: qsTr("Tag the last file played in each folder")
                    detail: qsTr("Moves the last-seen tag to the file you open, keeping your other tags.")
                }
                SettingsChoice { label: qsTr("Tag color"); model: [qsTr("Blue")]; enabled: false }
                SettingsText { secondary: true; text: qsTr("The Qt prototype leaves Finder tags unchanged.") }
            }
            Rule {}
            Column {
                width: parent.width; spacing: 8
                Option {
                    label: qsTr("Save watch progress in Finder comments")
                    detail: qsTr("Adds the watched percentage to the file’s comment, keeping your other notes.")
                }
                SettingsText { secondary: true; text: qsTr("Requires permission to control Finder.") }
                SettingsText {
                    visible: Qt.platform.os === "osx"
                    linkColor: ui.accent; textFormat: Text.StyledText
                    text: qsTr("<a href='automation'>Open Automation Settings…</a>")
                    onLinkActivated: Qt.openUrlExternally("x-apple.systempreferences:com.apple.preference.security?Privacy_Automation")
                }
            }
        }
        SettingsText {
            secondary: true
            text: Qt.platform.os === "osx" ? qsTr("Finder integration is unavailable in this build. Player still remembers playback position and subtitle timing locally.")
                                            : qsTr("Finder is a macOS feature. Player remembers playback position and subtitle timing locally on this device.")
        }
    }
    Column {
        width: parent.width; spacing: 14; visible: integration.page === 5
        SettingsText { text: qsTr("Find and download subtitles for the video you’re watching.") }
        SettingsChoice { label: qsTr("Default language"); model: [qsTr("System language")]; enabled: false }
        SettingsCheck { enabled: false; text: qsTr("Save downloaded subtitles beside the media file") }
        SettingsText { secondary: true; text: qsTr("Subtitle downloads are unavailable in this build. You can still open local subtitle files.") }
        SettingsCard {
            spacing: 16
            SettingsText { heading: true; text: qsTr("Credentials") }
            Item {
                width: parent.width; height: 20
                SettingsText { text: qsTr("No API key configured") }
                SettingsButton { anchors.right: parent.right; text: qsTr("Add API key…"); enabled: false }
            }
            SettingsText { secondary: true; text: qsTr("Sign in to use your account’s download allowance.") }
            SettingsField { placeholderText: qsTr("Username"); enabled: false }
            SettingsField { placeholderText: qsTr("Password"); enabled: false; echoMode: TextInput.Password }
            Row {
                spacing: 8
                SettingsButton { text: qsTr("Sign in"); enabled: false }
                SettingsButton { text: qsTr("Continue without account"); enabled: false }
            }
        }
        SettingsText { secondary: true; text: qsTr("This prototype does not read or store credentials or send file fingerprints to OpenSubtitles.") }
        SettingsText {
            secondary: true; textFormat: Text.StyledText; linkColor: ui.accent
            text: qsTr("Change how subtitles look in <a href='subtitles'>Subtitles settings</a>.")
            onLinkActivated: integration.styling()
        }
    }
    Column {
        width: parent.width; spacing: 20; visible: integration.page === 6
        SettingsText {
            textFormat: Text.StyledText; secondary: true; linkColor: ui.accent
            text: qsTr("<a href='tvmaze'>TVmaze</a> matches series by show name, season and episode. Lookups are unavailable in this build. No file or folder names are sent.")
            onLinkActivated: Qt.openUrlExternally("https://www.tvmaze.com/")
        }
        SettingsCard {
            spacing: 18
            SettingsText { heading: true; text: qsTr("History cards") }
            Option {
                label: qsTr("Show series posters")
                detail: qsTr("Show the full series cover on each card. When it is off or no poster is found, the card shows a frame from the local file.")
            }
            Option {
                label: qsTr("Use high-resolution posters")
                detail: qsTr("Download the original poster for sharper covers on Retina displays. Uses more data and disk space.")
            }
            Rule {}
            Option {
                label: qsTr("Show episode titles and summaries")
                detail: qsTr("Add the episode’s title and a short summary under the series name.")
            }
            Option {
                label: qsTr("Use episode stills")
                detail: qsTr("When a card has no series poster, show TVmaze’s picture of the episode instead of a video frame.")
            }
            Rule {}
            Option {
                label: qsTr("Show season progress")
                detail: qsTr("Show how many of a season’s aired episodes you have finished, such as “Season 2 · 6 of 10 watched”.")
            }
            Option {
                label: qsTr("Flag missing episodes")
                detail: qsTr("List aired episodes missing from a folder, but only for seasons that have at least one file in it.")
            }
        }
        SettingsCard {
            spacing: 18
            SettingsText { heading: true; text: qsTr("Series details") }
            Option {
                label: qsTr("Show series details")
                detail: qsTr("Add an info button to each card with the network, premiere year, status, rating, genres, and summary.")
            }
            Option {
                label: qsTr("Include cast")
                detail: qsTr("List the main cast with photos. Choosing a person opens their TVmaze page.")
            }
        }
        SettingsCard {
            SettingsText { heading: true; text: qsTr("Playback") }
            Option { label: qsTr("Use TVmaze episode order for next and previous"); detail: qsTr("Go to the next episode by season and number instead of by file name.") }
        }
        SettingsCard {
            SettingsText { heading: true; text: qsTr("Subtitles") }
            Option { label: qsTr("Improve OpenSubtitles searches"); detail: qsTr("Search with the series’ official name and IMDb number.") }
        }
        SettingsCard {
            SettingsText { heading: true; text: qsTr("Matching") }
            Option { label: qsTr("Match alternate and translated titles"); detail: qsTr("Recognize a series by its other names.") }
        }
    }
}
