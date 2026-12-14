import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: wave
    color: ui.background
    signal closeRequested()
    property real span: 30
    property real origin: 0
    property var lines: []
    property real bufferedStart: 0
    property real bufferedSpan: 0
    property Item dragging: null
    property bool following: false
    property real dragTime: 0
    readonly property bool gesture: dragging !== null
    readonly property bool editing: enabled && search.activeFocus
    property bool searchExpanded: false
    function focusSearch() {
        searchExpanded = true
        search.forceActiveFocus()
        search.selectAll()
    }
    function endSearch() {
        search.clear()
        searchExpanded = false
        plot.forceActiveFocus()
    }
    readonly property bool mac: Qt.platform.os === "osx"
    readonly property bool narrow: width < 680
    readonly property bool shortDrawer: height < 165
    readonly property int inset: width < 400 ? 6 : 12
    readonly property string audioLabel: {
        const track = playback.audioTracks.find(t => t.selected)
        if (!track) return qsTr("No audio track")
        return (track.title || qsTr("Audio %1").arg(track.trackId)) +
                (track.codec ? " · " + track.codec.toUpperCase() : "")
    }
    function cancelDrag() {
        dragTime = 0
        dragging = null
    }
    function finishDrag() {
        // Keep the preview in place through the commit. rowsChanged replaces
        // it with the saved positions, unless the shift was a no-op.
        if (dragTime !== 0) subtitleSync.shift(dragTime, following)
        if (gesture) cancelDrag()
    }
    function affected(cue) {
        // Scoped shifts use original cue times, even after earlier edits
        // have changed the order in which lines appear on screen.
        return gesture && (!following || cue.sourceStart >= dragging.modelData.sourceStart)
    }
    readonly property var layout: {
        const visible = []
        const lanes = []
        const ends = [-Infinity, -Infinity, -Infinity]
        for (let i = 0; i < lines.length; ++i) {
            const cue = lines[i]
            const delta = affected(cue) ? dragTime : 0
            if (cue.end + delta > origin && cue.start + delta < origin + span)
                visible.push({ index: i, start: cue.start + delta, end: cue.end + delta })
        }
        if (gesture && following) visible.sort((a, b) => a.start - b.start)
        let count = 1
        for (const cue of visible) {
            let lane = 0
            while (lane < 2 && ends[lane] > cue.start) ++lane
            ends[lane] = cue.end
            lanes[cue.index] = lane
            count = Math.max(count, lane + 1)
        }
        return { lanes, count }
    }
    function refresh(reload = true) {
        if (!enabled) return
        // Move existing cue items on each scroll tick. Refill before reaching
        // the edge so neighboring lines are also available during a drag.
        if (reload || bufferedSpan !== span || Math.abs(origin - bufferedStart) > span / 2) {
            bufferedStart = origin
            bufferedSpan = span
            lines = subtitleSync.range(origin - span, span * 3)
        }
        subtitleSync.waveform(origin, span)
        graph.requestPaint()
    }
    function center(t) {
        origin = Math.max(0, Math.min(t - span / 2, playback.duration - span))
        refresh(false)
    }
    function showLine(t) {
        follow.checked = false
        center(t)
    }
    function pan(seconds) { showLine(origin + span / 2 + seconds) }
    function zoom(factor, anchor) {
        const at = origin + span * anchor
        span = Math.max(2, Math.min(120, span * factor))
        showLine(at + (.5 - anchor) * span)
    }
    function resume() {
        if (!enabled) return
        bufferedSpan = 0
        if (follow.checked) center(playback.position)
        else refresh()
    }
    onEnabledChanged: {
        if (enabled) Qt.callLater(resume)
        else { search.clear(); searchExpanded = false; cancelDrag(); subtitleSync.stopWaveform() }
    }
    Connections {
        target: playback
        function onMediaChanging() { follow.checked = true; wave.span = 30 }
        function onChanged() {
            if (wave.enabled && follow.checked && !wave.gesture && !scrub.pressed &&
                    (playback.position < wave.origin || playback.position > wave.origin + .9 * wave.span))
                wave.center(playback.position)
        }
    }
    Connections {
        target: subtitleSync
        function onSourceChanged() { search.clear() }
        function onRowsChanged() {
            if (search.text) search.updateResults(!search.results.length)
            if (wave.gesture) wave.cancelDrag()
            // Deferring this by one event turn paints the old positions on release.
            if (wave.enabled) wave.refresh()
        }
        function onSelectionChanged() {
            if (search.results.length)
                search.current = search.results.findIndex(row => row.index === subtitleSync.selected)
            if (wave.gesture && wave.dragging.modelData.index !== subtitleSync.selected) wave.cancelDrag()
        }
        function onWaveformChanged() { if (wave.enabled) graph.requestPaint() }
    }
    Rectangle { width: parent.width; height: 1; color: ui.border }
    Row {
        x: wave.inset; y: 12; spacing: 8; height: 28
        visible: !wave.shortDrawer && searchBox.x > title.width + 48
        Glyph { width: 16; height: 16; symbol: "audio"; ink: ui.text; anchors.verticalCenter: parent.verticalCenter }
        SettingsText {
            id: title; width: implicitWidth; heading: true; text: qsTr("Visual Subtitle Sync")
            anchors.verticalCenter: parent.verticalCenter
        }
        SettingsText {
            width: Math.max(0, searchBox.x - title.width - 60); secondary: true; font.pixelSize: 11
            anchors.verticalCenter: parent.verticalCenter; maximumLineCount: 1; elide: Text.ElideRight
            text: "—   " + wave.audioLabel
        }
    }
    SyncButton {
        id: openSearch; objectName: "syncOpenSearch"
        visible: wave.shortDrawer && !wave.searchExpanded
        anchors.right: undo.left; anchors.rightMargin: 4; y: close.y
        symbol: "search"; Accessible.name: qsTr("Find a subtitle line")
        onClicked: wave.focusSearch()
    }
    Rectangle {
        id: searchBox
        visible: !wave.shortDrawer || wave.searchExpanded
        anchors.right: undo.left; anchors.rightMargin: wave.shortDrawer ? 4 : 8; y: close.y
        width: Math.min(300, undo.x - wave.inset - anchors.rightMargin,
                        wave.width >= 580 ? Math.max(212, wave.width - 535) : 300)
        height: 28; radius: 7; color: ui.field
        border.color: search.activeFocus ? ui.accent : ui.border
        HistoryGlyph { x: 8; anchors.verticalCenter: parent.verticalCenter; symbol: "search" }
        TextField {
            id: search; objectName: "syncSearch"
            anchors.fill: parent; leftPadding: 30; rightPadding: buttons.width + 6
            font.pixelSize: 12; color: ui.text; placeholderTextColor: ui.muted
            selectionColor: ui.accent; selectedTextColor: ui.accentInk; background: null
            placeholderText: qsTr("Find a subtitle line"); Accessible.name: placeholderText
            property var results: []
            property int current: -1
            function visit(index) {
                const n = results.length
                if (!n) return
                current = (Math.max(-1, index) + n) % n
                const line = results[current]
                subtitleSync.select(line.index)
                wave.showLine(line.start)
            }
            function updateResults(reveal) {
                results = text.trim() ? subtitleSync.findLines(text) : []
                current = results.findIndex(row => row.index === subtitleSync.selected)
                if (reveal && results.length) visit(0)
            }
            onTextChanged: updateResults(true)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Down || event.key === Qt.Key_Up ||
                    event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    const back = event.key === Qt.Key_Up || (event.modifiers & Qt.ShiftModifier)
                    visit(current + (back ? -1 : 1))
                    event.accepted = true
                } else if (event.key === Qt.Key_Escape) {
                    wave.endSearch()
                    event.accepted = true
                }
            }
        }
        Row {
            id: buttons; anchors.right: parent.right; anchors.rightMargin: 3; height: parent.height
            Text {
                objectName: "syncResultCount"
                visible: !!search.text.trim(); height: parent.height; verticalAlignment: Text.AlignVCenter
                text: !search.results.length ? qsTr("No match") : search.current < 0 ?
                      qsTr("%1 found").arg(search.results.length) : (search.current + 1) + "/" + search.results.length
                color: ui.muted; font.pixelSize: 11
            }
            component FindButton: ToolButton {
                required property string symbol
                width: 22; height: 28; focusPolicy: Qt.NoFocus
                background: Rectangle { implicitWidth: 20; radius: 5; color: parent.hovered ? ui.track : "transparent" }
                contentItem: Item {
                    Glyph { anchors.centerIn: parent; width: 13; height: 13; ink: ui.text; symbol: parent.parent.symbol }
                }
            }
            FindButton {
                visible: search.results.length > 1; symbol: "earlier"; Accessible.name: qsTr("Previous match")
                onClicked: search.visit(search.current - 1)
            }
            FindButton {
                objectName: "syncNextMatch"
                visible: search.results.length > 1; symbol: "later"; Accessible.name: qsTr("Next match")
                onClicked: search.visit(search.current + 1)
            }
            FindButton {
                visible: !!search.text || wave.shortDrawer; symbol: "close"; Accessible.name: qsTr("Clear search")
                onClicked: wave.endSearch()
            }
        }
    }
    SyncButton {
        id: undo; objectName: "syncUndo"
        anchors.right: save.left; anchors.rightMargin: wave.shortDrawer ? 4 : 8; y: close.y
        enabled: subtitleSync.canUndo && !wave.gesture; symbol: "undo"
        text: wave.width < 580 || wave.shortDrawer ? "" : qsTr("Undo shift"); Accessible.name: qsTr("Undo shift")
        onClicked: subtitleSync.undo()
    }
    SyncButton {
        id: save; objectName: "syncExport"
        anchors.right: close.left; anchors.rightMargin: wave.shortDrawer ? 4 : 8; y: close.y
        enabled: subtitleSync.hasCues && !wave.gesture
        symbol: "export"; text: wave.width < 470 || wave.shortDrawer ? "" : qsTr("Export…")
        Accessible.name: qsTr("Export synced subtitles")
        onClicked: subtitleSync.exportFile(subtitleSync.styled)
    }
    SyncButton {
        id: close; x: parent.width - width - wave.inset; y: wave.shortDrawer ? 4 : 12
        symbol: "close"; Accessible.name: qsTr("Close visual subtitle sync"); onClicked: wave.closeRequested()
    }
    Row {
        id: controls
        visible: !wave.shortDrawer || !wave.searchExpanded
        x: wave.inset; y: wave.shortDrawer ? 4 : 48; spacing: wave.width < 400 ? 4 : 8
        enabled: !wave.gesture
        SyncButton {
            visible: !wave.shortDrawer || wave.width >= 410
            symbol: "earlier"; Accessible.name: qsTr("Earlier section"); enabled: wave.origin > 0
            onClicked: wave.pan(-.75 * wave.span)
        }
        SyncButton {
            visible: !wave.shortDrawer || wave.width >= 410
            symbol: "later"; Accessible.name: qsTr("Later section"); enabled: wave.origin + wave.span < playback.duration
            onClicked: wave.pan(.75 * wave.span)
        }
        SyncButton {
            symbol: "target"; text: wave.narrow ? "" : qsTr("Center on cursor"); Accessible.name: qsTr("Center on cursor")
            onClicked: { follow.checked = true; wave.center(playback.position) }
        }
        SettingsCheck {
            id: follow; width: wave.narrow ? 68 : 105; anchors.verticalCenter: parent.verticalCenter
            checked: true; text: wave.narrow ? qsTr("Follow") : qsTr("Follow cursor")
            onToggled: if (checked) wave.center(playback.position)
        }
        SettingsCheck {
            id: snapping; width: 56; checked: true; text: qsTr("Snap")
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    SettingsText {
        y: 54; anchors.right: parent.right; anchors.rightMargin: wave.inset
        font.pixelSize: 11; secondary: true; width: implicitWidth
        visible: !wave.shortDrawer && x > controls.x + controls.width + 6
        text: wave.span.toFixed(1) + " s" + (wave.width < 760 ? "" : wave.mac ? qsTr("   ⌘ scroll to zoom") : qsTr("   Ctrl scroll to zoom"))
    }
    Rectangle {
        id: plot
        objectName: "subtitleTimeline"
        x: wave.inset; y: controls.y + 36; width: parent.width - 2*x
        height: Math.max(1, parent.height - y - (wave.shortDrawer ? 4 : 32))
        clip: true; radius: 6; color: ui.surface(.035)
        activeFocusOnTab: true
        Accessible.name: qsTr("Subtitle timeline")
        Keys.onPressed: event => {
            if (!visible || (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right)
                || event.modifiers & (Qt.AltModifier | Qt.MetaModifier)) return
            event.accepted = true
            if (subtitleSync.selected < 0 || wave.gesture) return
            const step = event.modifiers & Qt.ShiftModifier ? .01 : .1
            subtitleSync.shift(event.key === Qt.Key_Left ? -step : step, !!(event.modifiers & Qt.ControlModifier))
        }
        readonly property real interval: [1,2,5,10,15,30,60].find(v => v * width / wave.span >= 90) || 60
        // Match the Swift timeline's three lanes at 92, 115 and 138 pt.
        readonly property real cueTop: Math.round(Math.min(92, height * 92 / 174))
        readonly property int laneCount: wave.layout.count
        readonly property real cueHeight: Math.min(21, Math.floor((height - cueTop - 2 * (laneCount - 1)) / laneCount))
        Repeater {
            model: Math.ceil(wave.span / plot.interval) + 1
            Rectangle {
                required property int index
                readonly property int second: (Math.ceil(wave.origin / plot.interval) + index) * plot.interval
                x: Math.round((second - wave.origin) * plot.width / wave.span)
                y: 21; width: 1; height: Math.max(0, plot.height - y - 14); color: ui.border
                Text {
                    y: -18; x: Math.max(-parent.x + 2, -width / 2); color: ui.muted; font.pixelSize: 10
                    visible: parent.x + x + width <= plot.width
                    text: Math.floor(parent.second / 60) + ":" + String(parent.second % 60).padStart(2, "0")
                }
            }
        }
        Canvas {
            id: graph
            width: parent.width; height: Math.max(1, Math.min(52, plot.cueTop - 22))
            y: Math.round((plot.cueTop + 20 - height) / 2)
            property color ink: ui.muted
            onInkChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                const points = subtitleSync.peaks(wave.origin, wave.span, Math.floor(width/2))
                ctx.fillStyle = ink
                for (let i = 0; i < points.length; ++i) {
                    const h = Math.max(1, height * Math.sqrt(points[i]))
                    ctx.fillRect(2*i, (height - h) / 2, 1, h)
                }
            }
        }
        MouseArea {
            id: scrub
            anchors.fill: parent
            function seek(x) { playback.seek(wave.origin + Math.max(0, Math.min(1, x / width)) * wave.span) }
            onPressed: mouse => { plot.forceActiveFocus(); seek(mouse.x) }
            onPositionChanged: mouse => { if (pressed) seek(mouse.x) }
        }
        Repeater {
            // A timing edit changes the coordinates, not the number of cues.
            // Keep their text and pointer handlers alive across the drop.
            model: wave.lines.length
            Rectangle {
                id: block
                objectName: "waveformCue"
                required property int index
                readonly property var modelData: wave.lines[index]
                readonly property bool selected: modelData.index === subtitleSync.selected
                readonly property bool moving: wave.dragTime !== 0 && wave.affected(modelData)
                x: (modelData.start + (moving ? wave.dragTime : 0) - wave.origin) * plot.width / wave.span
                width: Math.max(3, (modelData.end - modelData.start) * plot.width / wave.span - 1)
                height: plot.cueHeight; y: plot.cueTop + (wave.layout.lanes[index] || 0) * (height + 2)
                z: selected ? 2 : 1
                color: Qt.rgba(ui.accent.r, ui.accent.g, ui.accent.b, selected ? .85 : moving ? .5 : .28)
                radius: 4
                Text {
                    x: Math.max(0, -block.x) + 6; width: Math.max(0, block.width - x - 4)
                    height: parent.height; visible: height >= 13 && width > 8; text: block.modelData.text
                    textFormat: Text.PlainText; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
                    color: block.selected ? ui.accentInk : ui.text; font.pixelSize: 10
                }
                MouseArea {
                    anchors.fill: parent; cursorShape: Qt.SizeHorCursor
                    property real startX
                    onPressed: mouse => {
                        plot.forceActiveFocus()
                        wave.following = !!(mouse.modifiers & Qt.ControlModifier)
                        wave.dragging = block
                        startX = mapToItem(plot, mouse.x, mouse.y).x
                        subtitleSync.select(block.modelData.index)
                    }
                    onPositionChanged: mouse => {
                        if (wave.dragging !== block) return
                        let px = mapToItem(plot, mouse.x, mouse.y).x - startX
                        let raw = px * wave.span / plot.width
                        const snap = snapping.checked && !(mouse.modifiers & Qt.AltModifier)
                        wave.dragTime = Math.abs(px) < 3 ? 0 : snap ? subtitleSync.snap(raw, wave.span * 8 / plot.width) : raw
                    }
                    onCanceled: if (wave.dragging === block) wave.cancelDrag()
                    onReleased: if (wave.dragging === block) wave.finishDrag()
                }
            }
        }
        Rectangle {
            z: 4; y: 21; height: Math.max(0, parent.height - y - 14); width: 2; color: ui.accent
            x: (playback.position - wave.origin) * plot.width / wave.span
        }
        Rectangle {
            anchors.fill: parent; z: 5; radius: plot.radius
            visible: plot.activeFocus; color: "transparent"; border.color: ui.accent
        }
    }
    // Receive both axes of a trackpad gesture, including over draggable cues.
    // Leave clicks and drags to the controls underneath.
    MouseArea {
        anchors.fill: parent
        z: 1
        acceptedButtons: Qt.NoButton
        onWheel: event => {
            event.accepted = true
            if (wave.gesture || scrub.pressed || plot.width <= 0) return
            const pixels = event.pixelDelta
            const precise = pixels.x !== 0 || pixels.y !== 0
            const d = precise ? pixels : event.angleDelta
            const delta = Math.abs(d.x) > Math.abs(d.y) ? d.x : d.y
            if (!delta) return
            if (event.modifiers & Qt.ControlModifier) {
                const anchor = Math.max(0, Math.min(1, (event.x - plot.x) / plot.width))
                const factor = precise ? Math.exp(-Math.max(-80, Math.min(80, delta)) * .012)
                                       : Math.pow(1.25, -delta / 120)
                wave.zoom(factor, anchor)
            } else {
                wave.pan(wave.span * (precise ? delta / plot.width : -delta / 1200))
            }
        }
    }
    SettingsText {
        visible: !wave.shortDrawer
        x: wave.inset; y: parent.height - 24; width: Math.max(0, delay.x - x - 8)
        maximumLineCount: 1; elide: Text.ElideRight; secondary: true; font.pixelSize: 11
        textFormat: Text.PlainText
        text: subtitleSync.status || (search.current >= 0 && search.current < search.results.length ?
              search.results[search.current].text : subtitleSync.waveformStatus || (!subtitleSync.hasTrack ?
              qsTr("Choose a subtitle track or open a subtitle file.") :
              qsTr("Drag a line to shift timing. %1 drag to shift from that line onward.").arg(wave.mac ? "⌘" : "Ctrl")))
    }
    SettingsText {
        id: delay; width: implicitWidth; y: parent.height - 24; visible: !wave.shortDrawer
        anchors.right: hint.left; anchors.rightMargin: 8
        font.pixelSize: 11; color: ui.accent
        readonly property real preview: playback.subtitleDelay + (wave.following ? 0 : wave.dragTime)
        text: qsTr("Delay %1 s").arg((preview >= 0 ? "+" : "") + preview.toFixed(2)) +
              (subtitleSync.rate === 1 ? "" : " · " + subtitleSync.rate.toFixed(4) + "×")
    }
    SettingsText {
        id: hint; width: implicitWidth; y: parent.height - 24; visible: !wave.shortDrawer
        anchors.right: parent.right; anchors.rightMargin: wave.inset; secondary: true; font.pixelSize: 11
        text: wave.narrow ? "" : qsTr("%1 bypass snap · Esc cancel").arg(wave.mac ? "⌥" : "Alt")
    }
}
