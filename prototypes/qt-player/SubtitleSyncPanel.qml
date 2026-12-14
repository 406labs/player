import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: pane
    color: ui.background
    required property bool visual
    signal toggleVisual()
    signal closeRequested()
    signal lineRequested(real time)
    readonly property bool editing: search.activeFocus && enabled
    readonly property bool hasLine: subtitleSync.selected >= 0
    readonly property bool compactHeight: height < 580
    property bool follow: true
    function stamp(seconds) {
        const n = Math.floor(Math.max(0, seconds))
        return Math.floor(n / 60) + ":" + String(n % 60).padStart(2, "0")
    }
    function center() {
        if (enabled && follow && !search.text && subtitleSync.current >= 0 && subtitleSync.current < transcript.count)
            transcript.positionViewAtIndex(subtitleSync.current, ListView.Center)
    }
    onEnabledChanged: {
        if (enabled) Qt.callLater(center)
        else search.focus = false
    }
    Connections {
        target: subtitleSync
        function onSourceChanged() {
            search.clear()
            following.checked = false
            pane.follow = true
        }
        function onCurrentChanged() { pane.center() }
        function onRowsChanged() { if (pane.enabled) Qt.callLater(pane.center) }
    }
    Rectangle { width: 1; height: parent.height; color: ui.border }
    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true; contentWidth: width; contentHeight: body.height + 32
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        Column {
            id: body
            x: 16; y: 16; width: scroll.width - 32; spacing: pane.compactHeight ? 6 : 12
            Column {
                id: panelHeader
                width: parent.width; spacing: pane.compactHeight ? 6 : 10
                Item {
                    width: parent.width; height: 28
                    SettingsText {
                        anchors.verticalCenter: parent.verticalCenter
                        heading: true; font.pixelSize: 15; text: qsTr("Subtitle timing")
                    }
                    SyncButton {
                        anchors.right: parent.right; symbol: "close"; Accessible.name: qsTr("Close subtitle timing")
                        onClicked: pane.closeRequested()
                    }
                }
                SettingsText { secondary: true; text: qsTr("Pause on a spoken line, then match it below.") }
                SyncButton {
                    symbol: "audio"; selected: pane.visual
                    text: pane.visual ? qsTr("Hide visual timeline") : qsTr("Open visual timeline")
                    onClicked: pane.toggleVisual()
                }
                Item {
                    objectName: "subtitleTrackLabel"
                    visible: !subtitleSync.hasTrack || !!subtitleSync.track
                    width: parent.width; height: 20
                    Glyph { width: 16; height: 16; symbol: "cc"; ink: ui.muted; anchors.verticalCenter: parent.verticalCenter }
                    SettingsText {
                        x: 24; width: parent.width - x; anchors.verticalCenter: parent.verticalCenter
                        secondary: true; maximumLineCount: 1; elide: Text.ElideMiddle
                        text: subtitleSync.track || qsTr("Subtitles off")
                    }
                }
                SettingsField {
                    id: search; objectName: "subtitleSearch"; height: 33; leftPadding: 30; rightPadding: 28
                    placeholderText: qsTr("Search words in any order"); Accessible.name: qsTr("Find a subtitle line")
                    background: Rectangle {
                        radius: 7; color: ui.surface(.05); border.color: search.activeFocus ? ui.accent : "transparent"
                    }
                    HistoryGlyph { x: 9; anchors.verticalCenter: parent.verticalCenter; symbol: "search" }
                    onTextChanged: subtitleSync.query = text
                    onAccepted: if (transcript.count > 0) {
                        subtitleSync.select(transcript.model[0].index)
                        pane.forceActiveFocus()
                    }
                    SyncButton {
                        visible: !!parent.text; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        symbol: "close"; Accessible.name: qsTr("Clear search"); onClicked: search.clear()
                    }
                }
                Item {
                    width: parent.width; height: 28
                    SettingsText {
                        secondary: true; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter
                        text: transcript.count === 1 ? qsTr("1 line") : qsTr("%1 lines").arg(transcript.count)
                    }
                    SyncButton {
                        anchors.right: parent.right
                        symbol: "follow"; selected: pane.follow
                        text: pane.follow ? qsTr("Following") : qsTr("Follow")
                        onClicked: { pane.follow = !pane.follow; pane.center() }
                    }
                }
            }
            ListView {
                id: transcript
                width: parent.width
                height: Math.max(110,
                                 scroll.height - panelHeader.height - panelFooter.height - 32 - body.spacing * 2)
                clip: true; spacing: 5
                model: subtitleSync.rows
                ScrollBar.vertical: ScrollBar {}
                onMovementStarted: pane.follow = false
                SettingsText {
                    y: Math.min(24, parent.height / 4)
                    visible: transcript.count === 0; secondary: true
                    text: search.text ? qsTr("No matching lines.") : subtitleSync.hasTrack ? "" : qsTr("Choose a subtitle track or open a subtitle file.")
                }
                delegate: CueRow {
                    id: line
                    required property var modelData
                    width: transcript.width - 10
                    text: modelData.text
                    timestamp: pane.stamp(modelData.start)
                    jumpLabel: qsTr("Jump to subtitle at %1").arg(timestamp)
                    selected: subtitleSync.selected === modelData.index
                    current: pane.enabled && playback.position >= modelData.start && playback.position < modelData.end
                    onClicked: {
                        pane.forceActiveFocus()
                        subtitleSync.select(modelData.index)
                        pane.follow = false
                        if (pane.visual) pane.lineRequested(modelData.start)
                    }
                    onDoubleClicked: jumpRequested()
                    onJumpRequested: playback.seek(Math.max(0, modelData.start))
                }
            }
            Column {
                id: panelFooter
                width: parent.width; spacing: pane.compactHeight ? 6 : 12
                Rectangle { width: parent.width; height: 1; color: ui.border }
                SettingsText { visible: !!text; text: subtitleSync.status; secondary: true }
                SyncButton {
                    width: parent.width; height: 36; primary: true; enabled: pane.hasLine
                    symbol: "target"; text: qsTr("Match to %1").arg(pane.stamp(playback.position))
                    onClicked: subtitleSync.match(false)
                }
                SyncButton {
                    width: parent.width; visible: subtitleSync.anchored; enabled: pane.hasLine
                    text: qsTr("Match second point to fix drift")
                    onClicked: subtitleSync.match(true)
                }
                SettingsCheck { id: following; visible: pane.hasLine; text: qsTr("Shift only from the selected line onward") }
                Row {
                    width: parent.width; spacing: 6
                    Column {
                        width: parent.width - earlier.width - later.width - 12
                        SettingsText { heading: true; font.pixelSize: 12; text: qsTr("Subtitle delay") }
                        SettingsText {
                            color: ui.accent; font.pixelSize: 12; font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace"
                            text: (playback.subtitleDelay >= 0 ? "+" : "") + playback.subtitleDelay.toFixed(2) + " s" +
                                  (subtitleSync.rate === 1 ? "" : " · " + subtitleSync.rate.toFixed(4) + "×")
                        }
                    }
                    SyncButton { id: earlier; enabled: subtitleSync.hasTrack; text: "−0.1s"; onClicked: subtitleSync.shift(-.1, pane.hasLine && following.checked) }
                    SyncButton { id: later; enabled: subtitleSync.hasTrack; text: "+0.1s"; onClicked: subtitleSync.shift(.1, pane.hasLine && following.checked) }
                }
                Item {
                    width: parent.width; height: 28
                    SyncButton { id: reset; text: qsTr("Reset"); enabled: subtitleSync.hasTrack; onClicked: subtitleSync.reset() }
                    SyncButton {
                        x: reset.width + 5; symbol: "undo"; Accessible.name: qsTr("Undo shift")
                        enabled: subtitleSync.canUndo; onClicked: subtitleSync.undo()
                    }
                    SyncButton {
                        anchors.right: parent.right; enabled: subtitleSync.selected >= 0 || transcript.count > 0
                        text: qsTr("Export synced subtitles…")
                        onClicked: formats.popup()
                        Menu {
                            id: formats
                            MenuItem { text: qsTr("Export SRT…"); onTriggered: subtitleSync.exportFile(false) }
                            MenuItem { text: qsTr("Export ASS…"); enabled: subtitleSync.styled; onTriggered: subtitleSync.exportFile(true) }
                        }
                    }
                }
            }
        }
    }
}
