import QtQuick

// The time ruler, audio waveform and position line shared by the sync drawers.
// Children declared by a drawer sit above the waveform and below the position line.
Rectangle {
    id: plot
    required property var source
    property real span: 30
    property real origin: 0
    property bool follow: true
    // Set while a drawer drags something, so the view stays where it is.
    property bool held: false
    property bool seekOnPress: true
    // Seconds to move the waveform while previewing a new audio offset.
    property real shift: 0
    property real waveBottom: height
    property real waveLimit: 52
    readonly property bool scrubbing: scrub.pressed
    signal moved()

    clip: true; radius: 6; color: ui.surface(.035)
    activeFocusOnTab: true

    function load() {
        source.waveform(origin, span)
        graph.requestPaint()
    }
    function repaint() { graph.requestPaint() }
    function center(t) {
        origin = Math.max(0, Math.min(t - span / 2, playback.duration - span))
        moved()
    }
    function show(t) {
        follow = false
        center(t)
    }
    function pan(seconds) { show(origin + span / 2 + seconds) }
    function zoom(factor, anchor) {
        const at = origin + span * anchor
        span = Math.max(2, Math.min(120, span * factor))
        show(at + (.5 - anchor) * span)
    }
    function resume() {
        if (follow) center(playback.position)
        else moved()
    }
    function seekTo(x) { playback.seek(origin + Math.max(0, Math.min(1, x / width)) * span) }
    // x is relative to this timeline. Wheels also work over the drawer around it.
    function wheel(event, x) {
        event.accepted = true
        if (held || scrub.pressed || width <= 0) return
        const pixels = event.pixelDelta
        const precise = pixels.x !== 0 || pixels.y !== 0
        const d = precise ? pixels : event.angleDelta
        const delta = Math.abs(d.x) > Math.abs(d.y) ? d.x : d.y
        if (!delta) return
        if (event.modifiers & Qt.ControlModifier) {
            const anchor = Math.max(0, Math.min(1, x / width))
            const factor = precise ? Math.exp(-Math.max(-80, Math.min(80, delta)) * .012)
                                   : Math.pow(1.25, -delta / 120)
            zoom(factor, anchor)
        } else {
            pan(span * (precise ? delta / width : -delta / 1200))
        }
    }
    onShiftChanged: graph.requestPaint()
    Connections {
        target: playback
        function onMediaChanging() { plot.follow = true; plot.span = 30 }
        function onChanged() {
            if (plot.enabled && plot.follow && !plot.held && !scrub.pressed &&
                    (playback.position < plot.origin || playback.position > plot.origin + .9 * plot.span))
                plot.center(playback.position)
        }
    }
    readonly property real interval: [1,2,5,10,15,30,60].find(v => v * width / span >= 90) || 60
    Repeater {
        model: Math.ceil(plot.span / plot.interval) + 1
        Rectangle {
            required property int index
            readonly property int second: (Math.ceil(plot.origin / plot.interval) + index) * plot.interval
            x: Math.round((second - plot.origin) * plot.width / plot.span)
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
        objectName: "waveformGraph"
        width: parent.width; height: Math.max(1, Math.min(plot.waveLimit, plot.waveBottom - 22))
        y: Math.round((plot.waveBottom + 20 - height) / 2)
        property color ink: ui.muted
        onInkChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            const points = plot.source.peaks(plot.origin - plot.shift, plot.span, Math.floor(width/2))
            // Very wide timelines get fewer bars than one every two pixels.
            const step = width / points.length
            const bar = Math.max(1, Math.floor(step / 2))
            ctx.fillStyle = ink
            for (let i = 0; i < points.length; ++i) {
                const h = Math.max(1, height * Math.sqrt(points[i]))
                ctx.fillRect(Math.round(i * step), (height - h) / 2, bar, h)
            }
        }
    }
    MouseArea {
        id: scrub
        anchors.fill: parent
        enabled: plot.seekOnPress
        onPressed: mouse => { plot.forceActiveFocus(); plot.seekTo(mouse.x) }
        onPositionChanged: mouse => { if (pressed) plot.seekTo(mouse.x) }
    }
    Rectangle {
        z: 4; y: 21; height: Math.max(0, parent.height - y - 14); width: 2; color: ui.accent
        x: (playback.position - plot.origin) * plot.width / plot.span
    }
    Rectangle {
        anchors.fill: parent; z: 5; radius: plot.radius
        visible: plot.activeFocus; color: "transparent"; border.color: ui.accent
    }
}
