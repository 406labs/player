import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: wave
    color: ui.background
    signal closeRequested()
    property alias span: plot.span
    property alias origin: plot.origin
    property var lines: []
    property real bufferedStart: 0
    property real bufferedSpan: 0
    property Item dragging: null
    property bool following: false
    property real dragTime: 0
    property bool together: false
    property real dragFrom: 0
    readonly property bool gesture: dragging !== null
    // Fixing drift: a pinned line stays put and dragging another line stretches the timing.
    property bool drifting: false
    readonly property bool stretching: gesture && drifting && dragging !== audioDrag && subtitleSync.pinned >= 0
    readonly property var stretch: stretching && dragTime !== 0 ?
        subtitleSync.stretched(dragging.modelData.index, dragging.modelData.start + dragTime) : ({})
    function startDrift() {
        cancelDrag()
        selectTrack(false)
        if (subtitleSync.selected < 0 && subtitleSync.current >= 0) subtitleSync.select(subtitleSync.current)
        drifting = true
    }
    function endDrift() {
        if (!drifting) return
        cancelDrag()
        if (subtitleSync.detecting) subtitleSync.cancelDetection()
        subtitleSync.setPin(-1)
        drifting = false
    }
    readonly property bool movingAudio: gesture && (dragging === audioDrag || together)
    readonly property bool movingCues: gesture && (dragging !== audioDrag || together)
    readonly property bool hasAudio: playback.hasVideo && playback.audioTracks.some(t => t.selected)
    property bool audioSelected: false
    function selectTrack(audio) {
        cancelDrag()
        searchExpanded = false
        audioSelected = audio
        plot.forceActiveFocus()
    }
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
    function beginDrag(item, modifiers) {
        // A detection in progress replaces the subtitle timing when it finishes.
        if (subtitleSync.detecting && item !== audioDrag) return
        together = !drifting && !!(modifiers & Qt.ShiftModifier) && hasAudio && subtitleSync.hasTrack
        following = !drifting && !together && item !== audioDrag && !!(modifiers & Qt.ControlModifier)
        dragFrom = playback.audioDelay
        dragging = item
        if (movingAudio) playback.holdFrame()
    }
    function previewDrag(px, modifiers) {
        if (Math.abs(px) < 3) { dragTime = 0; return }
        let delta = px * span / plot.width
        // The waveform cache covers one visible range beyond each edge.
        if (movingAudio) delta = Math.max(-span, Math.min(span, delta))
        if (controls.snap && !(modifiers & Qt.AltModifier)) {
            const tolerance = span * 8 / plot.width
            delta = dragging === audioDrag ? audioWave.snap(delta, tolerance)
                                          : subtitleSync.snap(delta, tolerance, !together)
        }
        dragTime = delta
    }
    function cancelDrag() {
        const held = movingAudio
        dragTime = 0
        dragging = null
        together = false
        if (held) playback.releaseFrame()
    }
    function finishDrag() {
        if (movingAudio) {
            const delta = audioDrag.offset - dragFrom
            const paired = together
            dragging = null
            together = false
            dragTime = 0
            if (delta !== 0) {
                if (paired) subtitleSync.shiftBoth(delta)
                else playback.setDelay(true, dragFrom + delta)
            }
            playback.releaseFrame()
            return
        }
        // Keep the preview in place until rowsChanged supplies the saved cues.
        if (dragTime !== 0 && stretching) subtitleSync.stretch(dragging.modelData.index, dragging.modelData.start + dragTime)
        else if (dragTime !== 0) subtitleSync.shift(dragTime, following)
        if (gesture) cancelDrag()
    }
    Connections {
        target: playback
        function onTracksChanged() { if (wave.movingAudio) wave.cancelDrag() }
        function onMediaChanging() { wave.cancelDrag() }
        function onSeekRequested() { if (wave.movingAudio) wave.cancelDrag() }
        function onChanged() {
            if (wave.movingAudio && playback.audioDelay !== wave.dragFrom) wave.cancelDrag()
        }
    }
    function affected(cue) {
        // Scoped shifts use original cue times, even after earlier edits
        // have changed the order in which lines appear on screen.
        if (stretching) return cue.index === dragging.modelData.index || stretch.rate !== undefined
        return movingCues && (!following || cue.sourceStart >= dragging.modelData.sourceStart)
    }
    // Where a cue is drawn during the current gesture.
    function placed(cue) {
        if (stretch.rate !== undefined)
            return { start: cue.sourceStart * stretch.rate + stretch.offset + cue.shift,
                     end: cue.sourceEnd * stretch.rate + stretch.offset + cue.shift }
        const delta = affected(cue) ? dragTime : 0
        return { start: cue.start + delta, end: cue.end + delta }
    }
    readonly property var layout: {
        const visible = []
        const lanes = []
        const ends = [-Infinity, -Infinity, -Infinity]
        for (let i = 0; i < lines.length; ++i) {
            const cue = placed(lines[i])
            if (cue.end > origin && cue.start < origin + span)
                visible.push({ index: i, start: cue.start, end: cue.end })
        }
        if (dragging && (following || stretching)) visible.sort((a, b) => a.start - b.start)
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
        plot.load()
    }
    function showLine(t) { plot.show(t) }
    function resume() {
        if (!enabled) return
        bufferedSpan = 0
        plot.resume()
    }
    onEnabledChanged: {
        if (enabled) Qt.callLater(resume)
        else { search.clear(); searchExpanded = false; endDrift(); cancelDrag(); audioWave.stop() }
    }
    Connections {
        target: subtitleSync
        function onSourceChanged() { search.clear(); wave.endDrift() }
        function onRowsChanged() {
            if (search.text) search.updateResults(!search.results.length)
            if (wave.movingCues) wave.cancelDrag()
            // Deferring this by one event turn paints the old positions on release.
            if (wave.enabled) wave.refresh()
        }
        function onSelectionChanged() {
            if (search.results.length)
                search.current = search.results.findIndex(row => row.index === subtitleSync.selected)
            if (wave.dragging && wave.dragging !== audioDrag && wave.dragging.modelData.index !== subtitleSync.selected) wave.cancelDrag()
        }
    }
    Rectangle { width: parent.width; height: 1; color: ui.border }
    WaveControls {
        id: controls
        timeline: plot
        readonly property real room: searchBox.x - wave.inset - 8
        narrow: room < 420
        sections: room >= 260
        visible: !wave.shortDrawer && room >= 180
        x: wave.inset; y: close.y; spacing: 6
        enabled: !wave.gesture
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
            onActiveFocusChanged: if (activeFocus) wave.audioSelected = false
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
        anchors.right: save.visible ? save.left : close.left; anchors.rightMargin: wave.shortDrawer ? 4 : 8; y: close.y
        enabled: subtitleSync.canUndo && !wave.gesture; symbol: "undo"
        text: wave.width < 580 || wave.shortDrawer ? "" : qsTr("Undo"); Accessible.name: qsTr("Undo timing change")
        onClicked: subtitleSync.undo()
    }
    SyncButton {
        id: save; objectName: "syncExport"
        visible: !wave.shortDrawer || wave.searchExpanded || wave.width >= 480
        anchors.right: close.left; anchors.rightMargin: wave.shortDrawer ? 4 : 8; y: close.y
        enabled: subtitleSync.hasCues && !wave.gesture
        symbol: "export"; text: wave.width < 470 || wave.shortDrawer ? "" : qsTr("Export…")
        Accessible.name: qsTr("Export synced subtitles")
        onClicked: subtitleSync.exportFile(subtitleSync.styled)
    }
    SyncButton {
        id: close; x: parent.width - width - wave.inset; y: wave.shortDrawer ? 4 : 12
        symbol: "close"; Accessible.name: qsTr("Close sync panel"); onClicked: wave.closeRequested()
    }
    SyncAdjustments {
        id: tools
        x: wave.inset; y: wave.shortDrawer ? 4 : 48
        room: (wave.shortDrawer ? openSearch.x - 4 : wave.width - wave.inset) - x
        visible: !wave.drifting && (!wave.shortDrawer || !wave.searchExpanded)
        enabled: !wave.gesture
        audio: wave.audioSelected
        hasAudio: wave.hasAudio
        audioOffset: audioDrag.offset
        subtitleOffset: playback.subtitleDelay + (wave.movingCues && !wave.following ? wave.dragTime : 0)
        onSelected: audio => wave.selectTrack(audio)
        onDriftRequested: wave.startDrift()
    }
    DriftControls {
        id: driftTools
        x: tools.x; y: tools.y
        room: tools.room
        hasAudio: wave.hasAudio
        visible: wave.drifting && (!wave.shortDrawer || !wave.searchExpanded)
        enabled: !wave.gesture
        onReveal: time => wave.showLine(time)
        onDone: wave.endDrift()
    }
    SettingsText {
        readonly property Item row: wave.drifting ? driftTools : tools
        x: row.x + row.width + 12; y: tools.y + 6
        width: Math.max(0, wave.width - x - wave.inset)
        visible: !wave.shortDrawer && width > 90
        font.pixelSize: 11; secondary: true; maximumLineCount: 1; elide: Text.ElideRight
        horizontalAlignment: Text.AlignRight
        text: wave.drifting ? (subtitleSync.rate === 1 ? "" : qsTr("Drift %1×").arg(subtitleSync.rate.toFixed(4))) :
              ((width >= 420 && wave.hasAudio && subtitleSync.hasTrack ?
               qsTr("Shift-drag to move both") + "   ·   " : "") +
              wave.audioLabel + "  ·  " + wave.span.toFixed(1) + " s" +
              (width < 280 ? "" : wave.mac ? qsTr("   ⌘ scroll to zoom") : qsTr("   Ctrl scroll to zoom")))
    }
    WaveTimeline {
        id: plot
        objectName: "syncTimeline"
        held: wave.gesture; waveBottom: cueTop
        shift: wave.movingAudio ? wave.dragTime : 0
        onMoved: wave.refresh(false)
        x: wave.inset; y: tools.y + 36; width: parent.width - 2*x
        height: Math.max(1, parent.height - y - (wave.shortDrawer ? 4 : 32))
        Accessible.name: qsTr("Audio and subtitle timeline")
        // Plain and Shift arrows fall through and seek, as everywhere else in Player.
        // Ctrl (Command on macOS) nudges from the selected line onward; Shift makes the step finer.
        Keys.onPressed: event => {
            if (!visible || (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right)
                || !(event.modifiers & Qt.ControlModifier)
                || event.modifiers & (Qt.AltModifier | Qt.MetaModifier)) return
            event.accepted = true
            if (wave.gesture || subtitleSync.detecting) return
            const step = event.modifiers & Qt.ShiftModifier ? .01 : .1
            const delta = event.key === Qt.Key_Left ? -step : step
            if (wave.drifting && subtitleSync.pinned >= 0) subtitleSync.stretchBy(subtitleSync.selected, delta)
            else if (wave.drifting) subtitleSync.shift(delta, false)
            else tools.adjust(delta, true)
        }
        readonly property real cueTop: subtitleSync.hasCues ?
            Math.round(20 + (height - 20) * .55) : height
        MouseArea {
            id: audioDrag; objectName: "audioDrag"
            enabled: wave.hasAudio
            y: 20; width: parent.width; height: plot.cueTop - y
            cursorShape: audioWave.ready ? Qt.SizeHorCursor : Qt.ArrowCursor
            readonly property real offset: Math.round((playback.audioDelay + plot.shift) * 100) / 100
            property real startX
            property int startModifiers
            property bool clicked
            onPressed: mouse => {
                if (!wave.drifting) wave.selectTrack(true)
                startX = mouse.x
                startModifiers = mouse.modifiers
                clicked = true
            }
            onPositionChanged: mouse => {
                const px = mouse.x - startX
                if (clicked) {
                    if (Math.abs(px) < 3) return
                    clicked = false
                    if (!audioWave.ready || wave.drifting) return
                    wave.beginDrag(audioDrag, startModifiers)
                }
                if (wave.dragging === audioDrag) wave.previewDrag(px, mouse.modifiers)
            }
            onCanceled: if (wave.dragging === audioDrag) wave.cancelDrag()
            onReleased: mouse => {
                if (wave.dragging === audioDrag) wave.finishDrag()
                else if (clicked) plot.seekTo(mouse.x)
            }
        }
        SettingsText {
            objectName: "audioSyncStatus"
            anchors.centerIn: audioDrag; width: parent.width - 24
            horizontalAlignment: Text.AlignHCenter
            visible: !!text; secondary: true; font.pixelSize: 11
            maximumLineCount: 1; elide: Text.ElideRight
            text: audioWave.status
        }
        readonly property int laneCount: wave.layout.count
        readonly property real cueHeight: Math.min(21, Math.floor((height - cueTop - 2 * (laneCount - 1)) / laneCount))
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
                readonly property bool pinned: wave.drifting && modelData.index === subtitleSync.pinned
                readonly property bool moving: wave.dragTime !== 0 && wave.affected(modelData)
                readonly property var place: wave.dragTime !== 0 ? wave.placed(modelData) : modelData
                x: (place.start - wave.origin) * plot.width / wave.span
                width: Math.max(3, (place.end - place.start) * plot.width / wave.span - 1)
                height: plot.cueHeight; y: plot.cueTop + (wave.layout.lanes[index] || 0) * (height + 2)
                z: selected ? 2 : 1
                color: Qt.rgba(ui.accent.r, ui.accent.g, ui.accent.b, selected ? .85 : moving ? .5 : .28)
                border.width: pinned ? 1.5 : 0; border.color: ui.text
                radius: 4
                Text {
                    x: Math.max(0, -block.x) + 6; width: Math.max(0, block.width - x - 4)
                    height: parent.height; visible: height >= 13 && width > 8; text: block.modelData.text
                    textFormat: Text.PlainText; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
                    color: block.selected ? ui.accentInk : ui.text; font.pixelSize: 10
                }
                MouseArea {
                    anchors.fill: parent; cursorShape: block.pinned && subtitleSync.pinned >= 0 ? Qt.ArrowCursor : Qt.SizeHorCursor
                    property real startX
                    onPressed: mouse => {
                        wave.selectTrack(false)
                        // The pinned line stays put while drift is fixed around it.
                        if (block.pinned) { subtitleSync.select(block.modelData.index); return }
                        wave.beginDrag(block, mouse.modifiers)
                        startX = mapToItem(plot, mouse.x, mouse.y).x
                        subtitleSync.select(block.modelData.index)
                    }
                    onPositionChanged: mouse => {
                        if (wave.dragging !== block) return
                        wave.previewDrag(mapToItem(plot, mouse.x, mouse.y).x - startX, mouse.modifiers)
                    }
                    onCanceled: if (wave.dragging === block) wave.cancelDrag()
                    onReleased: if (wave.dragging === block) wave.finishDrag()
                }
            }
        }
        Item {
            objectName: "syncPinMarker"
            readonly property real at: (subtitleSync.pinTime - wave.origin) * plot.width / wave.span
            visible: wave.drifting && subtitleSync.pinned >= 0 && at >= 0 && at <= plot.width
            x: Math.round(at) - 1; y: 0; z: 3
            width: 2; height: plot.height
            Rectangle { width: 2; height: parent.height; color: ui.text; opacity: .7 }
            Glyph { x: -6; y: 1; width: 14; height: 14; symbol: "pin"; ink: ui.text }
        }
    }
    // Receive both axes of a trackpad gesture, including over draggable cues.
    // Leave clicks and drags to the controls underneath.
    MouseArea {
        anchors.fill: parent
        z: 1
        acceptedButtons: Qt.NoButton
        onWheel: event => plot.wheel(event, event.x - plot.x)
    }
    SettingsText {
        visible: !wave.shortDrawer
        x: wave.inset; y: parent.height - 24; width: Math.max(0, hint.x - x - 8)
        maximumLineCount: 1; elide: Text.ElideRight; secondary: true; font.pixelSize: 11
        textFormat: Text.PlainText
        text: subtitleSync.status || (search.current >= 0 && search.current < search.results.length ?
              search.results[search.current].text : wave.audioSelected ?
              qsTr("Pause on a moment you can hear, then drag its sound to the line.") : !subtitleSync.hasTrack ?
              qsTr("Choose a subtitle track or open a subtitle file.") : wave.drifting && subtitleSync.pinned < 0 ?
              qsTr("Detect drift finds it from the audio. For the best result, first line up the line you're on and pin it.") : wave.drifting ?
              qsTr("Detect drift finds the speed through the pin. Or drag a line far from the pin onto its sound.") :
              qsTr("Drag a line to shift timing. %1 drag to shift from that line onward.").arg(wave.mac ? "⌘" : "Ctrl"))
    }
    SettingsText {
        id: hint; width: implicitWidth; y: parent.height - 24; visible: !wave.shortDrawer
        anchors.right: parent.right; anchors.rightMargin: wave.inset; secondary: true; font.pixelSize: 11
        text: wave.narrow ? "" : wave.drifting ? qsTr("%1 bypass snap · %2 ← → nudge · Esc done").arg(wave.mac ? "⌥" : "Alt").arg(wave.mac ? "⌘" : "Ctrl") :
              qsTr("%1 bypass snap · Esc cancel").arg(wave.mac ? "⌥" : "Alt")
    }
}
