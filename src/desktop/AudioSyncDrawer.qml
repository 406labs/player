import QtQuick

Rectangle {
    id: panel
    color: ui.background
    signal closeRequested()
    readonly property alias span: plot.span
    readonly property alias origin: plot.origin
    property bool gesture: false
    property real dragTime: 0
    property real dragFrom: 0
    readonly property real saved: playback.audioDelay
    readonly property real offset: Math.round((saved + dragTime) * 100) / 100
    readonly property var track: playback.audioTracks.find(t => t.selected) || null
    readonly property bool mac: Qt.platform.os === "osx"
    readonly property bool shortDrawer: height < 165
    readonly property int inset: width < 400 ? 6 : 12
    // Labels shrink first, then navigation goes. The steps and Reset always fit.
    readonly property real room: width - 2 * inset - (shortDrawer ? 32 : 0)
    function cancelDrag() {
        if (!gesture) return
        gesture = false
        dragTime = 0
        playback.releaseFrame()
    }
    function finishDrag() {
        const target = offset
        gesture = false
        dragTime = 0
        if (target !== saved) playback.setDelay(true, target)
        playback.releaseFrame()
    }
    onEnabledChanged: {
        if (enabled) Qt.callLater(resume)
        else { cancelDrag(); audioWave.stop() }
    }
    function resume() { if (enabled) plot.resume() }
    function focusTimeline() { plot.forceActiveFocus() }
    Connections {
        target: playback
        function onTracksChanged() { panel.cancelDrag() }
        function onMediaChanging() { panel.cancelDrag() }
        // The drag was measured against a picture that is no longer there.
        function onSeekRequested() { panel.cancelDrag() }
        function onChanged() { if (panel.gesture && playback.audioDelay !== panel.dragFrom) panel.cancelDrag() }
    }
    Connections {
        target: audioWave
        function onChanged() { if (panel.enabled) plot.repaint() }
    }
    component Offset: SettingsText {
        objectName: "audioSyncOffset"
        width: implicitWidth; heading: true; color: ui.accent
        text: (panel.offset >= 0 ? "+" : "−") + Math.abs(panel.offset).toFixed(2) + " s"
        Accessible.name: qsTr("Audio offset %1").arg(text)
    }
    Rectangle { width: parent.width; height: 1; color: ui.border }
    Row {
        x: panel.inset; y: 12; spacing: 8; height: 28
        visible: !panel.shortDrawer
        Glyph { width: 16; height: 16; symbol: "audio"; ink: ui.text; anchors.verticalCenter: parent.verticalCenter }
        SettingsText {
            id: title; width: implicitWidth; heading: true; text: qsTr("Audio Sync")
            anchors.verticalCenter: parent.verticalCenter
        }
        SettingsText {
            width: Math.max(0, readout.x - title.width - 60); secondary: true; font.pixelSize: 11
            anchors.verticalCenter: parent.verticalCenter; maximumLineCount: 1; elide: Text.ElideRight
            textFormat: Text.PlainText
            text: panel.track ? "—   " + (panel.track.title || qsTr("Audio %1").arg(panel.track.trackId)) +
                                (panel.track.codec ? " · " + panel.track.codec.toUpperCase() : "") : ""
        }
    }
    Offset {
        id: readout
        visible: !panel.shortDrawer
        anchors.right: close.left; anchors.rightMargin: 12; anchors.verticalCenter: close.verticalCenter
    }
    SyncButton {
        id: close; x: parent.width - width - panel.inset; y: panel.shortDrawer ? 4 : 12
        symbol: "close"; Accessible.name: qsTr("Close audio sync"); onClicked: panel.closeRequested()
    }
    Row {
        id: tools
        x: panel.inset; y: panel.shortDrawer ? 4 : 48; spacing: panel.width < 400 ? 4 : 8
        enabled: !panel.gesture
        WaveControls {
            id: controls
            timeline: plot; spacing: tools.spacing
            narrow: panel.room < 720; options: panel.room >= 570; sections: panel.room >= 380
            visible: sections
        }
        component Step: SyncButton {
            required property real amount
            enabled: panel.track !== null
            text: (amount < 0 ? "−" : "+") + Math.abs(amount)
            Accessible.name: amount < 0 ? qsTr("Audio earlier by %1 s").arg(-amount) : qsTr("Audio later by %1 s").arg(amount)
            onClicked: playback.setDelay(true, panel.saved + amount)
        }
        Step { objectName: "audioSyncEarlier"; amount: -.1 }
        Step { amount: -.01 }
        Step { objectName: "audioSyncLaterFine"; amount: .01 }
        Step { amount: .1 }
        SyncButton {
            objectName: "audioSyncReset"
            enabled: panel.track !== null && panel.saved !== 0
            symbol: panel.room < 380 ? "undo" : ""; text: symbol ? "" : qsTr("Reset")
            Accessible.name: qsTr("Reset audio offset")
            onClicked: playback.setDelay(true, 0)
        }
    }
    SettingsText {
        y: 54; anchors.right: parent.right; anchors.rightMargin: panel.inset
        font.pixelSize: 11; secondary: true; width: implicitWidth
        visible: !panel.shortDrawer && x > tools.x + tools.width + 6
        text: plot.span.toFixed(1) + " s" + (panel.mac ? qsTr("   ⌘ scroll to zoom") : qsTr("   Ctrl scroll to zoom"))
    }
    WaveTimeline {
        id: plot
        objectName: "audioTimeline"
        source: audioWave; held: panel.gesture; seekOnPress: false; shift: panel.dragTime
        waveBottom: height - 14; waveLimit: Infinity
        onMoved: if (panel.enabled) load()
        x: panel.inset; y: tools.y + 36; width: parent.width - 2*x
        height: Math.max(1, parent.height - y - (panel.shortDrawer ? 4 : 32))
        Accessible.name: qsTr("Audio timeline")
        Keys.onPressed: event => {
            if (!visible || (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right)
                || event.modifiers & (Qt.AltModifier | Qt.MetaModifier | Qt.ControlModifier)) return
            event.accepted = true
            if (!panel.track || panel.gesture) return
            const step = event.modifiers & Qt.ShiftModifier ? .01 : .1
            playback.setDelay(true, panel.saved + (event.key === Qt.Key_Left ? -step : step))
        }
        MouseArea {
            id: grab
            anchors.fill: parent
            cursorShape: audioWave.ready ? Qt.SizeHorCursor : Qt.ArrowCursor
            property real startX
            property bool clicked
            onPressed: mouse => { plot.forceActiveFocus(); startX = mouse.x; clicked = true }
            onPositionChanged: mouse => {
                const px = mouse.x - startX
                if (clicked) {
                    if (Math.abs(px) < 3) return
                    clicked = false
                    if (!audioWave.ready) return
                    panel.dragFrom = panel.saved
                    panel.gesture = true
                    playback.holdFrame()
                }
                if (!panel.gesture) return
                // The waveform is loaded for one visible range on either side.
                const raw = Math.max(-plot.span, Math.min(plot.span, px * plot.span / plot.width))
                const snap = controls.snap && !(mouse.modifiers & Qt.AltModifier)
                panel.dragTime = snap ? audioWave.snap(raw, plot.span * 8 / plot.width) : raw
            }
            onCanceled: panel.cancelDrag()
            onReleased: mouse => {
                if (panel.gesture) panel.finishDrag()
                else if (clicked) plot.seekTo(mouse.x)
            }
        }
        SettingsText {
            objectName: "audioSyncStatus"
            anchors.centerIn: parent; width: Math.min(implicitWidth, parent.width - 24)
            horizontalAlignment: Text.AlignHCenter
            visible: !!text; secondary: true
            text: audioWave.status
        }
        Rectangle {
            visible: panel.shortDrawer
            anchors.right: parent.right; anchors.margins: 4; y: 2
            width: corner.width + 8; height: corner.height + 4; radius: 4; color: ui.background
            Offset { id: corner; objectName: "audioSyncShortOffset"; anchors.centerIn: parent; font.pixelSize: 12 }
        }
    }
    // Receive both axes of a trackpad gesture. Leave clicks and drags to the controls underneath.
    MouseArea {
        anchors.fill: parent
        z: 1
        acceptedButtons: Qt.NoButton
        onWheel: event => plot.wheel(event, event.x - plot.x)
    }
    SettingsText {
        visible: !panel.shortDrawer
        x: panel.inset; y: parent.height - 24; width: Math.max(0, hint.x - x - 8)
        maximumLineCount: 1; elide: Text.ElideRight; secondary: true; font.pixelSize: 11
        text: qsTr("Pause on a moment you can hear, then drag its sound to the line.")
    }
    SettingsText {
        id: hint; width: implicitWidth; y: parent.height - 24; visible: !panel.shortDrawer
        anchors.right: parent.right; anchors.rightMargin: panel.inset; secondary: true; font.pixelSize: 11
        text: panel.width < 680 ? "" : qsTr("%1 bypass snap · Esc cancel").arg(panel.mac ? "⌥" : "Alt")
    }
}
