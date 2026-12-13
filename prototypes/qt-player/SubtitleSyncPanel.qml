import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: pane
    visible: false
    implicitWidth: Math.min(parent.width, Math.max(320, Math.min(parent.width * .46, 388)))
    color: ui.background; border.color: ui.border
    property bool visual: false
    readonly property bool editing: search.activeFocus && visible
    readonly property bool hasLine: subtitleSync.selected >= 0
    readonly property bool compactHeight: height < 580
    property bool follow: true
    function open(showWave) {
        visual = !!showWave
        visible = true
        follow = true
        center()
    }
    function close() { visible = false }
    function stamp(seconds) {
        let n = Math.floor(Math.max(0, seconds))
        return Math.floor(n / 60) + ":" + String(n % 60).padStart(2, "0")
    }
    function center() {
        if (!visible) return
        if (!search.text && subtitleSync.current >= 0 && subtitleSync.current < transcript.count)
            transcript.positionViewAtIndex(subtitleSync.current, ListView.Center)
        wave.center(playback.position)
    }
    onVisibleChanged: {
        subtitleSync.setActive(visible)
        if (!visible) {
            search.focus = false
            search.clear()
            following.checked = false
        }
    }
    onVisualChanged: if (visible) wave.center(playback.position)
    Shortcut {
        sequence: "Escape"; enabled: pane.visible
        onActivated: {
            if (wave.gesture) wave.cancelDrag()
            else pane.close()
        }
    }
    Connections {
        target: playback
        function onMediaChanging() { pane.close() }
        function onChanged() {
            if (pane.visible && pane.visual && pane.follow && !wave.gesture &&
                    (playback.position < wave.origin || playback.position > wave.origin + .85 * wave.span))
                wave.center(playback.position)
        }
    }
    Connections {
        target: subtitleSync
        function onSourceChanged() {
            search.clear()
            following.checked = false
            pane.follow = true
            if (pane.visible) Qt.callLater(pane.center)
        }
        function onCurrentChanged() {
            if (pane.visible && !search.text && pane.follow && subtitleSync.current >= 0)
                transcript.positionViewAtIndex(subtitleSync.current, ListView.Center)
        }
        function onRowsChanged() {
            if (!pane.visible) return
            if (pane.visual) wave.refresh()
            if (pane.follow) Qt.callLater(pane.center)
        }
        function onWaveformChanged() { if (wave.visible) graph.requestPaint() }
    }
    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true; contentWidth: width; contentHeight: body.height + 28
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical.policy: contentHeight > height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        Column {
            id: body
            x: 14; y: 14; width: Math.max(260, scroll.width - 28); spacing: pane.compactHeight ? 6 : 10
            Column {
                id: panelHeader
                width: parent.width; spacing: pane.compactHeight ? 5 : 8
                Item {
                    width: parent.width; height: 22
                    SettingsText { title: true; text: qsTr("Subtitle timing") }
                    SettingsButton {
                        anchors.right: parent.right; text: "×"; Accessible.name: qsTr("Close subtitle panel")
                        onClicked: pane.close()
                    }
                }
                SettingsText { secondary: true; text: qsTr("Pause on a spoken line, then match it below.") }
                Flow {
                    width: parent.width; spacing: 6
                    SettingsButton {
                        primary: pane.visual
                        text: pane.visual ? qsTr("Hide visual timeline") : qsTr("Open visual timeline")
                        onClicked: pane.visual = !pane.visual
                    }
                    SettingsButton {
                        text: qsTr("Follow"); primary: pane.follow
                        onClicked: { pane.follow = !pane.follow; if (pane.follow) pane.center() }
                    }
                }
                Column {
                    id: wave
                    width: parent.width; visible: pane.visual; spacing: 6
                    property real span: 12
                    property real origin: 0
                    property Item dragging: null
                    readonly property bool gesture: dragging !== null
                    function cancelDrag() {
                        if (dragging) dragging.dragTime = 0
                        dragging = null
                    }
                    property var lines: []
                    function center(t) { pan(t - span / 2) }
                    function pan(t) {
                        origin = Math.max(0, Math.min(t, playback.duration - span))
                        refresh()
                    }
                    function refresh() {
                        if (!visible) return
                        lines = subtitleSync.range(origin, span)
                        subtitleSync.waveform(origin, span)
                        graph.requestPaint()
                    }
                    function zoom(factor) {
                        let at = pane.follow ? playback.position : origin + span / 2
                        span = Math.max(2, Math.min(120, span * factor))
                        center(at)
                    }
                    Row {
                        spacing: 5
                        SettingsButton {
                            text: "‹"; Accessible.name: qsTr("Pan earlier")
                            onClicked: { pane.follow = false; wave.pan(wave.origin - wave.span / 2) }
                        }
                        SettingsButton {
                            text: "›"; Accessible.name: qsTr("Pan later")
                            onClicked: { pane.follow = false; wave.pan(wave.origin + wave.span / 2) }
                        }
                        SettingsText {
                            width: body.width - 130; horizontalAlignment: Text.AlignHCenter
                            text: pane.stamp(wave.origin) + " – " + pane.stamp(wave.origin + wave.span)
                        }
                        SettingsButton { text: "−"; Accessible.name: qsTr("Zoom out"); onClicked: wave.zoom(2) }
                        SettingsButton { text: "+"; Accessible.name: qsTr("Zoom in"); onClicked: wave.zoom(.5) }
                    }
                    Rectangle {
                        id: plot
                        objectName: "subtitleTimeline"
                        activeFocusOnTab: true
                        Accessible.name: qsTr("Subtitle timeline")
                        border.color: activeFocus ? ui.accent : "transparent"
                        Keys.onPressed: event => {
                            if (!visible || (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right)
                                || event.modifiers & (Qt.AltModifier | Qt.MetaModifier)) return
                            event.accepted = true
                            if (!pane.hasLine || wave.gesture) return
                            const step = event.modifiers & Qt.ShiftModifier ? .01 : .1
                            subtitleSync.shift(event.key === Qt.Key_Left ? -step : step,
                                               !!(event.modifiers & Qt.ControlModifier))
                        }
                        clip: true; radius: 6
                        width: parent.width; height: 90; color: ui.field
                        Canvas {
                            id: graph
                            width: parent.width; height: 58
                            property color ink: ui.muted
                            onInkChanged: requestPaint()
                            onPaint: {
                                let ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                let points = subtitleSync.peaks(wave.origin, wave.span, width)
                                ctx.fillStyle = ink
                                for (let i = 0; i < points.length; ++i) {
                                    let h = Math.max(1, height * Math.sqrt(points[i]))
                                    ctx.fillRect(i, (height - h) / 2, 1, h)
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            function seek(x) { playback.seek(wave.origin + x / width * wave.span) }
                            onPressed: plot.forceActiveFocus()
                            onClicked: mouse => seek(mouse.x)
                        }
                        Repeater {
                            model: wave.lines
                            Rectangle {
                                id: block
                                required property var modelData
                                readonly property bool selected: modelData.index === subtitleSync.selected
                                property real dragTime: 0
                                x: (modelData.start + dragTime - wave.origin) * plot.width / wave.span
                                width: Math.max(3, (modelData.end - modelData.start) * plot.width / wave.span - 1)
                                height: 26; y: 60; z: selected ? 2 : 1
                                color: selected ? ui.accent : ui.button; radius: 3
                                Text {
                                    anchors.fill: parent; anchors.margins: 2; text: block.modelData.text
                                    textFormat: Text.PlainText; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
                                    color: block.selected ? ui.accentInk : ui.text; font.pixelSize: 11
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.SizeHorCursor
                                    property real startX
                                    onPressed: mouse => {
                                        plot.forceActiveFocus()
                                        wave.dragging = block
                                        startX = mapToItem(plot, mouse.x, mouse.y).x
                                        subtitleSync.select(block.modelData.index)
                                    }
                                    onPositionChanged: mouse => {
                                        if (wave.dragging !== block) return
                                        let px = mapToItem(plot, mouse.x, mouse.y).x - startX
                                        let raw = px * wave.span / plot.width
                                        block.dragTime = Math.abs(px) < 3 ? 0 : mouse.modifiers & Qt.AltModifier ?
                                                raw : subtitleSync.snap(raw, wave.span * 5 / plot.width)
                                    }
                                    onCanceled: if (wave.dragging === block) wave.cancelDrag()
                                    onReleased: {
                                        if (wave.dragging !== block) return
                                        let delta = block.dragTime
                                        wave.cancelDrag()
                                        if (delta !== 0) subtitleSync.shift(delta, following.checked)
                                    }
                                }
                            }
                        }
                        Rectangle {
                            z: 4; height: parent.height; width: 1; color: ui.ink
                            x: (playback.position - wave.origin) * plot.width / wave.span
                        }
                    }
                    SettingsText {
                        secondary: true; font.pixelSize: 11
                        text: subtitleSync.waveformStatus || qsTr("Click to seek. Drag a line to shift timing. Hold Alt to ignore snapping.")
                    }
                }
                SettingsText {
                    secondary: true; maximumLineCount: 1; elide: Text.ElideMiddle
                    text: subtitleSync.track || qsTr("Subtitles off")
                }
                SettingsField {
                    id: search; height: 28; rightPadding: 26
                    placeholderText: qsTr("Search words in any order"); Accessible.name: qsTr("Find a subtitle line")
                    onTextChanged: subtitleSync.query = text
                    onAccepted: if (transcript.count > 0) {
                        subtitleSync.select(transcript.model[0].index)
                        pane.forceActiveFocus()
                    }
                    SettingsButton {
                        visible: parent.text.length > 0
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: 4 }
                        text: "×"; Accessible.name: qsTr("Clear search"); onClicked: search.clear()
                    }
                }
            }
            ListView {
                id: transcript
                width: parent.width
                height: Math.max(pane.compactHeight ? 54 : 100,
                                 scroll.height - panelHeader.height - panelFooter.height - 28 - body.spacing * 2)
                clip: true; spacing: 2
                model: subtitleSync.rows
                ScrollBar.vertical: ScrollBar {}
                onMovementStarted: pane.follow = false
                SettingsText {
                    anchors.centerIn: parent; horizontalAlignment: Text.AlignHCenter
                    visible: transcript.count === 0; secondary: true
                    text: search.text ? qsTr("No matching lines.") : subtitleSync.track ? "" : qsTr("Select a text subtitle track in the playback bar.")
                }
                delegate: ItemDelegate {
                    id: line
                    required property var modelData
                    width: transcript.width - 10; padding: 6
                    height: Math.max(32, words.implicitHeight + 12)
                    readonly property bool selected: subtitleSync.selected === modelData.index
                    readonly property bool current: subtitleSync.current >= 0 && subtitleSync.currentStart === modelData.start
                    Accessible.name: modelData.text
                    onClicked: {
                        pane.forceActiveFocus()
                        subtitleSync.select(modelData.index)
                        if (pane.visual) {
                            pane.follow = false
                            wave.center(modelData.start)
                        }
                    }
                    onDoubleClicked: playback.seek(Math.max(0, modelData.start))
                    background: Rectangle {
                        radius: 5
                        color: line.selected ? ui.accent : line.hovered ? ui.field : "transparent"
                        border.color: line.current ? ui.accent : "transparent"
                    }
                    contentItem: Item {
                        SettingsText {
                            width: 54; font.pixelSize: 11
                            text: pane.stamp(line.modelData.start)
                            color: line.selected ? ui.accentInk : line.current ? ui.accent : ui.muted
                        }
                        SettingsText {
                            id: words; x: 58; width: parent.width - x; text: line.modelData.text
                            heading: line.current; color: line.selected ? ui.accentInk : ui.text
                        }
                    }
                }
            }
            Column {
                id: panelFooter
                width: parent.width; spacing: pane.compactHeight ? 6 : 9
                Rectangle { width: parent.width; height: 1; color: ui.border }
                SettingsText { visible: text.length > 0; text: subtitleSync.status; secondary: true }
                SettingsButton {
                    width: parent.width; height: 28; primary: true; enabled: pane.hasLine
                    text: qsTr("Match to %1").arg(pane.stamp(playback.position))
                    onClicked: subtitleSync.match(false)
                }
                SettingsButton {
                    width: parent.width; height: 26; visible: subtitleSync.anchored; enabled: pane.hasLine
                    text: qsTr("Match second point to fix drift")
                    onClicked: subtitleSync.match(true)
                }
                SettingsCheck { id: following; text: qsTr("Shift only from the selected line onward") }
                Row {
                    width: parent.width; spacing: 6
                    enabled: subtitleSync.track.length > 0 && (!following.checked || pane.hasLine)
                    SettingsText {
                        width: parent.width - earlier.width - later.width - 12
                        text: qsTr("Subtitle delay  %1 s").arg(playback.subtitleDelay.toFixed(2)) +
                              (subtitleSync.rate === 1 ? "" : " · " + subtitleSync.rate.toFixed(4) + "×")
                    }
                    SettingsButton { id: earlier; text: "−0.1s"; onClicked: subtitleSync.shift(-.1, following.checked) }
                    SettingsButton { id: later; text: "+0.1s"; onClicked: subtitleSync.shift(.1, following.checked) }
                }
                Flow {
                    width: parent.width; spacing: 6
                    SettingsButton { text: qsTr("Reset"); enabled: !!subtitleSync.track; onClicked: subtitleSync.reset() }
                    SettingsButton { text: qsTr("Undo"); enabled: subtitleSync.canUndo; onClicked: subtitleSync.undo() }
                    SettingsButton { text: qsTr("Export SRT…"); enabled: transcript.count > 0; onClicked: subtitleSync.exportFile(false) }
                    SettingsButton { text: qsTr("Export ASS…"); visible: subtitleSync.styled; onClicked: subtitleSync.exportFile(true) }
                }
            }
        }
    }
}
