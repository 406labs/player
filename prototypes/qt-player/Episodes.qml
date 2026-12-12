import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: panel
    required property color accent
    readonly property bool editing: visible && search.activeFocus
    signal closeRequested()
    color: "#f5182227"
    border.color: "#38464b"
    radius: 10
    width: Math.min(310, parent.width - 20)
    readonly property bool showFolder: height >= 166
    readonly property bool showFooter: height >= 205
    function centerCurrent() {
        if (list.currentIndex >= 0) list.positionViewAtIndex(list.currentIndex, ListView.Center)
    }
    function updateRecords() {
        if (!visible) return
        historyModel.refreshEpisodes(playback.episodes)
        Qt.callLater(panel.centerCurrent)
    }
    onVisibleChanged: if (visible) updateRecords()
    Connections {
        target: playback
        function onFolderChanged() { panel.updateRecords() }
        // The history index is updated after chapter loading in the same event.
        function onMediaReady() { Qt.callLater(panel.updateRecords) }
    }
    readonly property string folder: historyModel.folderName
    onFolderChanged: search.clear()
    component SideButton: Button {
        height: 28
        horizontalPadding: 9
        implicitWidth: Math.ceil(contentItem.implicitWidth) + leftPadding + rightPadding
        font.pixelSize: 12
        background: Rectangle {
            radius: 6
            color: parent.down ? "#43555d" : parent.hovered ? "#3a5059" : "#30434b"
            border.color: parent.visualFocus ? panel.accent : "transparent"
        }
        contentItem: Text {
            text: parent.text; font: parent.font; color: panel.accent
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        }
    }
    Text {
        objectName: "episodesTitle"
        anchors { left: parent.left; leftMargin: 14; right: actions.left; rightMargin: 8; verticalCenter: actions.verticalCenter }
        text: qsTr("Episodes")
        elide: Text.ElideRight
        font.bold: true; font.pixelSize: 15; color: "#eff5f7"
    }
    Row {
        id: actions
        objectName: "episodeActions"
        anchors { right: parent.right; rightMargin: 10; top: parent.top; topMargin: 9 }
        spacing: 5
        SideButton {
            objectName: "episodesHistory"
            text: qsTr("History")
            onClicked: { panel.closeRequested(); playback.showHistory() }
        }
        SideButton {
            objectName: "refreshEpisodes"
            text: qsTr("Refresh")
            Accessible.name: qsTr("Refresh episode folder")
            onClicked: playback.refreshEpisodes()
        }
        SideButton {
            text: "×"; width: 28; horizontalPadding: 0
            font.pixelSize: 18
            Accessible.name: qsTr("Close episodes")
            onClicked: panel.closeRequested()
        }
    }
    Text {
        visible: panel.showFolder
        x: 14; y: 39; width: parent.width - 28
        text: panel.folder; textFormat: Text.PlainText; elide: Text.ElideMiddle
        font.pixelSize: 12; color: "#b9ccd2"
    }
    TextField {
        id: search
        objectName: "episodeSearch"
        visible: panel.height >= 140
        x: 10; y: panel.showFolder ? 62 : 44; width: parent.width - 20; height: 30
        placeholderText: qsTr("Search episodes")
        placeholderTextColor: "#a8bbc2"
        color: "#eff5f7"
        background: Rectangle {
            radius: 6; color: "#26363c"
            border.color: search.activeFocus ? panel.accent : "#394b52"
        }
        Keys.onEscapePressed: { clear(); focus = false }
    }
    ListView {
        id: list
        objectName: "episodeList"
        anchors {
            fill: parent; margins: 8
            topMargin: search.visible ? search.y + search.height + 8 : 42
            bottomMargin: panel.showFooter ? 44 : 6
        }
        clip: true
        spacing: 4
        model: playback.episodes.map((name, index) => ({ name, index }))
            .filter(row => historyModel.matches(row.name, search.text))
        currentIndex: model.findIndex(row => row.index === playback.episode)
        ScrollBar.vertical: ScrollBar {}
        Text {
            visible: list.count === 0
            anchors.centerIn: parent
            text: qsTr("No matching episodes")
            color: "#b9ccd2"
        }
        delegate: ItemDelegate {
            id: episode
            required property var modelData
            readonly property var progress: highlighted
                ? historyModel.progress(playback.position, playback.duration)
                : historyModel.records[modelData.name] || {percent: 0, status: qsTr("Not started")}
            width: list.width - 6; height: Math.min(59, list.height)
            verticalPadding: 5
            highlighted: modelData.index === playback.episode
            Accessible.name: modelData.name + ", " + status.text
            background: Rectangle {
                radius: 7
                color: episode.highlighted ? "#2e444d" : episode.hovered || episode.visualFocus ? "#29373d" : "#1d2a30"
                border.color: episode.highlighted ? "#648d99" : "transparent"
            }
            contentItem: Item {
                Glyph {
                    x: 0; y: 1; width: 16; height: 16
                    visible: episode.highlighted
                    symbol: playback.paused ? "pause" : "play"
                    ink: panel.accent
                }
                Text {
                    x: 0; y: 1; width: 16
                    visible: !episode.highlighted
                    text: episode.progress.watched ? "✓" : "○"
                    color: episode.progress.watched ? panel.accent : "#acbec5"
                }
                Text {
                    x: 24; width: parent.width - 24
                    text: episode.modelData.name.replace(/\.[^.]+$/, "")
                    textFormat: Text.PlainText; font.pixelSize: 13
                    font.weight: episode.highlighted ? Font.DemiBold : Font.Normal
                    color: episode.highlighted ? panel.accent : "#e3ecef"
                    elide: Text.ElideMiddle
                }
                Text {
                    id: status
                    x: 24; y: 19; width: parent.width - 24
                    text: (episode.highlighted ? qsTr("Current · ") : "") + episode.progress.status
                        + (episode.progress.percent ? "  ·  " + episode.progress.percent + "%" : "")
                    font.pixelSize: 11; color: "#bbccd2"; elide: Text.ElideRight
                }
                Rectangle {
                    x: 24; y: 38; width: parent.width - 24; height: 3; radius: 1.5
                    visible: episode.progress.percent > 0
                    color: "#46575e"
                    Rectangle {
                        width: parent.width * episode.progress.percent / 100
                        height: parent.height; radius: 1.5; color: panel.accent
                    }
                }
            }
            onClicked: playback.openEpisode(modelData.index)
        }
    }
    Text {
        visible: panel.showFooter
        anchors { left: parent.left; leftMargin: 12; right: current.left; rightMargin: 6; verticalCenter: current.verticalCenter }
        text: historyModel.folderStatus || (playback.episodes.length === 1 ? qsTr("1 file") : qsTr("%1 files").arg(playback.episodes.length))
        elide: Text.ElideRight
        font.pixelSize: 12; color: "#b9ccd2"
    }
    SideButton {
        id: current
        visible: panel.showFooter
        objectName: "currentEpisode"
        anchors { right: parent.right; bottom: parent.bottom; margins: 8 }
        text: qsTr("Current episode")
        onClicked: { search.clear(); Qt.callLater(panel.centerCurrent) }
    }
}
