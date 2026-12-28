import QtQuick

// The videos that someone chose to create subtitles for, at the top of the form. Each one says what its
// subtitles would be made from, and can be changed.
Column {
    id: videos
    objectName: "batchVideos"
    property bool listed: false
    width: parent.width
    spacing: 6
    readonly property bool narrow: width < 350
    Item {
        width: parent.width
        height: videos.narrow && list.visible ? words.height + 7 + list.height : Math.max(words.height, list.visible ? list.height : 0)
        Column {
            id: words
            width: parent.width - (videos.narrow || !list.visible ? 0 : list.width + 10); spacing: 2
            SettingsText { objectName: "batchTitle"; heading: true; text: subtitleBatch.title }
            SettingsText { objectName: "batchSummary"; secondary: true; visible: !!text; text: subtitleBatch.summary }
        }
        SettingsButton {
            id: list
            objectName: "batchList"
            x: videos.narrow ? 0 : parent.width - width
            y: videos.narrow ? words.height + 7 : (parent.height - height) / 2
            visible: subtitleBatch.videos.length > 1
            height: 26
            text: videos.listed ? qsTr("Hide videos") : qsTr("See videos")
            onClicked: videos.listed = !videos.listed
        }
    }
    Column {
        visible: videos.listed || subtitleBatch.videos.length === 1
        width: parent.width; topPadding: 5; spacing: 5
        Repeater {
            // A count keeps the rows, and the focus, when a choice changes.
            model: subtitleBatch.videos.length
            SettingsChoice {
                required property int index
                readonly property var video: subtitleBatch.videos[index] || ({})
                objectName: "batchVideo" + index
                label: video.name || ""
                labelText.wrapMode: Text.NoWrap
                labelText.elide: Text.ElideMiddle
                stacked: videos.narrow
                labelWidth: stacked ? width : Math.round(width * .45)
                height: inputTop + 26
                enabled: !!video.read
                model: video.choices || []  // Before currentIndex, which a new list resets.
                currentIndex: video.choice || 0
                // What the choice comes to for this video.
                displayText: video.read ? video.made : qsTr("Looking…")
                refused: video.refused || []
                onChosen: choice => subtitleBatch.choose(index, choice)
            }
        }
    }
    Item { width: 1; height: 4; visible: excluded.visible }
    NoticeCard {
        id: excluded
        objectName: "batchLeftOut"
        visible: !!subtitleBatch.leftOut.title
        caution: true
        title: subtitleBatch.leftOut.title || ""
        text: subtitleBatch.leftOut.text || ""
    }
}
