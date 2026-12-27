import QtQuick

Column {
    id: page
    spacing: 20
    property bool confirmReset: false
    component Option: Column {
        required property string key
        required property string label
        required property string detail
        width: parent.width; spacing: 6
        SettingsCheck {
            objectName: "tvmaze_" + parent.key
            text: parent.label
            checked: tvmaze.options[parent.key]
            onToggled: tvmaze.setOption(parent.key, checked)
        }
        SettingsText { secondary: true; text: parent.detail }
    }
    component Rule: Rectangle { width: parent.width; height: 1; color: ui.border }

    SettingsText { title: true; text: qsTr("TVmaze") }
    SettingsText {
        textFormat: Text.StyledText; secondary: true; linkColor: ui.accent
        text: qsTr("Player looks series up on <a href='tvmaze'>TVmaze</a> by the show name in your file or folder name. Lookups are off until you enable a feature. Your media and full file paths stay on this device.")
        onLinkActivated: Qt.openUrlExternally("https://www.tvmaze.com/")
    }
    SettingsCard {
        spacing: 18
        SettingsText { heading: true; text: qsTr("History cards") }
        Option { key: "posters";
            label: qsTr("Show series posters")
            detail: qsTr("Fill the artwork area with the series poster. When this is off or no poster is found, the card shows a frame from the local file.")
        }
        Option { key: "highResolution"; enabled: tvmaze.options.posters
            label: qsTr("Use high-resolution posters")
            detail: qsTr("Download the original poster for sharper covers on Retina displays. Uses more data and disk space.")
        }
        Rule {}
        Option { key: "episodeDetails";
            label: qsTr("Show episode titles and summaries")
            detail: qsTr("Add the episode’s title and a short summary under the series name.")
        }
        Option { key: "stills";
            label: qsTr("Use episode stills")
            detail: qsTr("When a card has no series poster, show TVmaze’s picture of the episode instead of a video frame.")
        }
        Rule {}
        Option { key: "progress";
            label: qsTr("Show season progress")
            detail: qsTr("Show how many of a season’s aired episodes you have finished, such as “Season 2 · 6 of 10 watched”.")
        }
        Option { key: "missing";
            label: qsTr("Flag missing episodes")
            detail: qsTr("List aired episodes missing from a folder, but only for seasons that have at least one file in it.")
        }
    }
    SettingsCard {
        spacing: 18
        SettingsText { heading: true; text: qsTr("Series details") }
        Option { key: "details";
            label: qsTr("Show series details")
            detail: qsTr("Add an info button to each card with the network, premiere year, status, rating, genres, and summary.")
        }
        Option { key: "cast"; enabled: tvmaze.options.details
            label: qsTr("Include cast")
            detail: qsTr("List the main cast with photos. Choosing a person opens their TVmaze page.")
        }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Playback") }
        Option { key: "order"; label: qsTr("Use TVmaze episode order for next and previous"); detail: qsTr("Go to the next episode by season and number instead of by file name.") }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Subtitles") }
        Option { key: "hints"; label: qsTr("Improve subtitle searches"); detail: qsTr("When you search SubDL by title, find the series by its IMDb number.") }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Matching") }
        Option { key: "aliases"; label: qsTr("Match alternate and translated titles"); detail: qsTr("Recognize a series by its other names.") }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Storage") }
        SettingsText {
            secondary: true
            text: qsTr("Series data and images are cached locally for offline use. Clearing the cache keeps your manual show matches.")
        }
        Flow {
            width: parent.width; spacing: 8
            SettingsText { width: implicitWidth; text: qsTr("Cache: %1").arg(tvmaze.cacheSize) }
            SettingsButton { text: qsTr("Clear Cache"); onClicked: tvmaze.clearCache(false) }
            SettingsButton { text: qsTr("Reset Show Matches…"); onClicked: page.confirmReset = true }
        }
        Column {
            width: parent.width; spacing: 8; visible: page.confirmReset
            SettingsText { text: qsTr("Forget the shows you chose by hand and clear cached data?") }
            Row {
                spacing: 8
                SettingsButton { text: qsTr("Cancel"); onClicked: page.confirmReset = false }
                SettingsButton { text: qsTr("Reset Matches"); onClicked: { page.confirmReset = false; tvmaze.clearCache(true) } }
            }
        }
    }
    SettingsButton { text: qsTr("Turn off all TVmaze features"); onClicked: tvmaze.disable() }
}
