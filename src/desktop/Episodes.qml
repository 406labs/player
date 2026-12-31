import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: panel
    required property color accent
    readonly property bool editing: enabled && search.activeFocus
    // The file chosen here, which opens once its drive answers.
    property string chosen: ""
    property bool chapters: false
    readonly property bool hasChapters: nav.chapters.length > 0
    readonly property bool showFolder: height >= 190
    readonly property bool showFooter: height >= 255
    readonly property string folder: historyModel.folderName
    readonly property int currentIndex: chapters && enabled ? nav.chapterAt(playback.position) : playback.episode
    signal closeRequested()
    color: ui.background
    clip: true
    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: ui.border }
    // On narrow windows the panel covers the picture, where the wheel changes the volume.
    // A short list has nothing to scroll, so keep the wheel here.
    MouseArea {
        anchors.fill: parent
        z: -1
        acceptedButtons: Qt.NoButton
        onWheel: event => event.accepted = true
    }

    function centerCurrent() {
        if (enabled && list.currentIndex >= 0) list.positionViewAtIndex(list.currentIndex, ListView.Center)
    }
    function updateRecords() {
        if (!enabled) return
        historyModel.refreshEpisodes(playback.episodes)
        Qt.callLater(panel.centerCurrent)
    }
    onEnabledChanged: {
        if (enabled) updateRecords()
        else search.focus = false
    }
    onFolderChanged: search.clear()
    onCurrentIndexChanged: if (enabled && chapters && !search.text) Qt.callLater(panel.centerCurrent)
    onHasChaptersChanged: if (!hasChapters) chapters = false
    onChaptersChanged: { search.clear(); Qt.callLater(panel.centerCurrent) }
    Connections {
        target: playback
        function onFolderChanged() { panel.updateRecords() }
        function onMediaReady() { Qt.callLater(panel.updateRecords) }
    }

    component Section: Button {
        id: section
        property bool chapterTab: false
        readonly property bool chosen: panel.chapters === chapterTab
        height: 28; padding: 0; focusPolicy: Qt.TabFocus
        onClicked: panel.chapters = chapterTab
        Accessible.selected: chosen
        contentItem: Text {
            text: section.text; elide: Text.ElideRight
            font.pixelSize: panel.hasChapters ? 13 : 15; font.weight: Font.DemiBold
            color: section.chosen || section.hovered ? ui.text : ui.muted
            verticalAlignment: Text.AlignVCenter
        }
        background: Item {
            Rectangle {
                anchors.bottom: parent.bottom; height: 2; width: parent.width; radius: 1
                color: section.visualFocus ? ui.text : panel.accent
                visible: section.visualFocus || (panel.hasChapters && section.chosen)
            }
        }
    }
    component Action: SyncButton {
        required property string label
        Accessible.name: label
        ToolTip.visible: hovered; ToolTip.text: label; ToolTip.delay: 400
    }
    Section {
        id: title; objectName: "episodesTitle"
        x: 12; y: actions.y
        width: Math.min(implicitWidth, (actions.x - x - 8) / (panel.hasChapters ? 2 : 1))
        text: qsTr("Episodes")
    }
    Section {
        objectName: "chaptersTab"
        x: title.x + title.width + 10; y: actions.y
        width: Math.max(0, Math.min(implicitWidth, actions.x - x - 6))
        visible: panel.hasChapters; chapterTab: true
        text: qsTr("Chapters")
    }
    Row {
        id: actions; objectName: "episodeActions"
        anchors.right: parent.right; anchors.rightMargin: 12
        y: panel.height < 160 ? 5 : 12; spacing: 5
        Action {
            objectName: "episodesHistory"
            symbol: "history"; label: qsTr("Playback history")
            onClicked: { panel.closeRequested(); playback.showHistory() }
        }
        Action {
            objectName: "refreshEpisodes"
            visible: !panel.chapters
            symbol: "refresh"; label: qsTr("Refresh episode folder")
            onClicked: playback.refreshEpisodes()
        }
        Action { symbol: "close"; label: qsTr("Close sidebar"); onClicked: panel.closeRequested() }
    }
    SettingsText {
        visible: panel.showFolder; secondary: true; font.pixelSize: 11
        x: 12; y: 46; width: parent.width - 24
        text: panel.chapters ? playback.title : panel.folder
        maximumLineCount: 1; elide: Text.ElideMiddle
    }
    SettingsField {
        id: search; objectName: "episodeSearch"
        visible: panel.height >= 152
        onVisibleChanged: if (!visible) { clear(); focus = false }
        x: 12; y: panel.showFolder ? 71 : actions.y + actions.height + 6
        width: parent.width - 24; height: 33; leftPadding: 30; rightPadding: 29
        placeholderText: panel.chapters ? qsTr("Search chapters") : qsTr("Search episodes")
        Accessible.name: placeholderText
        background: Rectangle {
            radius: 7; color: ui.surface(.05)
            border.color: search.activeFocus ? panel.accent : "transparent"
        }
        HistoryGlyph { x: 9; anchors.verticalCenter: parent.verticalCenter; symbol: "search" }
        SyncButton {
            visible: !!search.text; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            symbol: "close"; Accessible.name: qsTr("Clear search"); onClicked: search.clear()
        }
        Keys.onEscapePressed: { clear(); focus = false }
    }
    Rectangle {
        id: divider; width: parent.width; height: 1; color: ui.border
        y: search.visible ? search.y + search.height + (panel.showFolder ? 12 : 6) : actions.y + actions.height + 5
    }
    ListView {
        id: list; objectName: "episodeList"
        x: 8; y: divider.y + 9; width: parent.width - 16
        height: Math.max(0, panel.height - y - (panel.showFooter ? 57 : 6))
        clip: true; spacing: 4; boundsBehavior: Flickable.StopAtBounds
        model: {
            const rows = panel.chapters
                ? nav.chapters.map((chapter, index) => ({ name: chapter.label, index, time: chapter.time }))
                : playback.episodes.map((name, index) => ({ name, index }))
            return rows.filter(row => historyModel.matches(row.name, search.text))
        }
        currentIndex: model.findIndex(row => row.index === panel.currentIndex)
        ScrollBar.vertical: ScrollBar {}
        SettingsText {
            visible: list.count === 0; anchors.centerIn: parent
            horizontalAlignment: Text.AlignHCenter; secondary: true
            text: panel.chapters ? qsTr("No matching chapters") : qsTr("No matching episodes")
        }
        delegate: panel.chapters ? chapterEntry : episodeEntry
    }
    Component {
        id: chapterEntry
        CueRow {
            required property var modelData
            width: list.width - 6
            text: modelData.name
            timestamp: nav.timestamp(modelData.time)
            jumpLabel: qsTr("Jump to chapter at %1").arg(timestamp)
            current: panel.currentIndex === modelData.index
            onClicked: jumpRequested()
            onJumpRequested: nav.jump(modelData.time)
        }
    }
    Component {
        id: episodeEntry
        ItemDelegate {
            id: row
            required property var modelData
            readonly property var progress: highlighted && panel.enabled
                ? historyModel.progress(playback.position, playback.duration)
                : historyModel.records[modelData.name] || {percent: 0, status: qsTr("Not started")}
            highlighted: modelData.index === panel.currentIndex
            width: list.width - 6; padding: 10
            height: details.height + 2 * padding
            Accessible.name: nameLabel.text + ", " + status.text
            background: Rectangle {
                radius: 8
                color: row.highlighted ? Qt.rgba(panel.accent.r, panel.accent.g, panel.accent.b, .12)
                     : row.hovered ? ui.field : ui.surface(.025)
                border.color: row.visualFocus ? ui.text : row.highlighted
                    ? Qt.rgba(panel.accent.r, panel.accent.g, panel.accent.b, .45) : "transparent"
            }
            contentItem: Item {
                Glyph {
                    y: 1; width: 18; height: 18
                    visible: row.highlighted || !row.progress.watched
                    symbol: row.highlighted ? (playback.paused ? "pause" : "play") : "playCircle"
                    ink: row.highlighted ? panel.accent : ui.muted
                }
                HistoryGlyph {
                    y: 1; width: 18; height: 18; symbol: "finished"; ink: panel.accent
                    visible: !row.highlighted && !!row.progress.watched
                }
                Column {
                    id: details; x: 28; width: parent.width - x; spacing: 5
                    SettingsText {
                        id: nameLabel
                        text: row.modelData.name.replace(/\.[^.]+$/, "")
                        font.pixelSize: 12; font.weight: row.highlighted ? Font.DemiBold : Font.Normal
                        maximumLineCount: 2; elide: Text.ElideRight; wrapMode: Text.Wrap
                    }
                    Item {
                        width: parent.width; height: 13
                        SettingsText {
                            id: status; width: parent.width - percent.width - 2
                            text: (row.highlighted ? qsTr("Current · ") : "") + row.progress.status
                            secondary: true; font.pixelSize: 10; maximumLineCount: 1; elide: Text.ElideRight
                        }
                        SettingsText {
                            id: percent; anchors.right: parent.right; width: implicitWidth
                            text: row.progress.percent ? row.progress.percent + "%" : ""
                            secondary: true; font.pixelSize: 10
                        }
                    }
                    Rectangle {
                        width: parent.width; height: 3; radius: 1.5
                        visible: row.progress.percent > 0; color: ui.border
                        Rectangle {
                            width: parent.width * row.progress.percent / 100
                            height: parent.height; radius: 1.5; color: panel.accent
                        }
                    }
                }
            }
            onClicked: {
                panel.chosen = playback.path.slice(0, playback.path.lastIndexOf("/") + 1) + playback.episodes[modelData.index]
                playback.openEpisode(modelData.index)
            }
        }
    }
    Rectangle {
        visible: panel.showFooter; y: panel.height - 49; width: parent.width; height: 1; color: ui.border
    }
    SettingsText {
        visible: panel.showFooter; secondary: true; font.pixelSize: 11
        anchors { left: parent.left; leftMargin: 12; right: current.left; rightMargin: 6; verticalCenter: current.verticalCenter }
        text: panel.chapters ? (nav.chapters.length === 1 ? qsTr("1 chapter") : qsTr("%1 chapters").arg(nav.chapters.length))
              : historyModel.folderStatus || (playback.episodes.length === 1 ? qsTr("1 file") : qsTr("%1 files").arg(playback.episodes.length))
        maximumLineCount: 1; elide: Text.ElideRight
    }
    SyncButton {
        id: current; objectName: "currentEpisode"
        visible: panel.showFooter
        anchors { right: parent.right; bottom: parent.bottom; margins: 10 }
        text: panel.chapters ? qsTr("Current chapter") : qsTr("Current episode")
        onClicked: { search.clear(); Qt.callLater(panel.centerCurrent) }
    }
}
