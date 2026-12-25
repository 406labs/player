import QtQuick
import QtQuick.Controls.Basic

Item {
    id: strip
    property bool preview: false
    readonly property int display: remaining ? 0 : ui.layout.time
    readonly property real duration: preview ? 236 : playback.duration
    property bool remaining: false
    readonly property bool dragging: slider.pressed || startGrip.pressed || endGrip.pressed
    readonly property bool showsLoop: !preview && (abLoop.pending || abLoop.looping) && duration > 0
    required property color accent
    function clock(t) {
        const n = Math.max(0, Math.floor(t))
        const m = Math.floor(n / 60)
        return (m >= 60 ? Math.floor(m / 60) + ":" + (m % 60).toString().padStart(2,"0") : m)
               + ":" + (n % 60).toString().padStart(2,"0")
    }
    component Time: Text {
        color: ui.muted
        font.pixelSize: 11
        font.family: Qt.platform.os === "windows" ? "Consolas" : Qt.platform.os === "osx" ? "Menlo" : "monospace"
        anchors.verticalCenter: parent.verticalCenter
    }
    Time {
        id: elapsed
        readonly property real current: strip.preview ? 84 : slider.pressed ? slider.valueAt(slider.position) : playback.position
        text: strip.remaining ? "−" + strip.clock(strip.duration - current) : strip.clock(current)
        visible: strip.display !== 3 && strip.width >= implicitWidth + 56
    }
    Time {
        id: total
        anchors.right: parent.right
        text: strip.display === 1 ? "−" + strip.clock(strip.duration - elapsed.current) : strip.clock(strip.duration)
        visible: !strip.remaining && strip.display < 2 && strip.width >= elapsed.implicitWidth + implicitWidth + 64
    }
    Slider {
        id: slider
        objectName: "timeline"
        focusPolicy: Qt.TabFocus
        readonly property real hoverSeconds: hover.second
        Accessible.name: qsTr("Playback position")
        Accessible.description: qsTr("%1 of %2").arg(strip.clock(playback.position)).arg(strip.clock(strip.duration))
        x: elapsed.visible ? elapsed.width + 8 : 0
        width: Math.max(0, strip.width - x - (total.visible ? total.width + 8 : 0))
        height: strip.height
        padding: 0
        enabled: !strip.preview && strip.duration > 0
        from: 0
        to: strip.duration > 0 ? strip.duration : 1
        value: strip.preview ? 84 : playback.position
        live: false
        onPressedChanged: {
            if (pressed) playback.beginScrub()
            else playback.endScrub()
        }
        onMoved: playback.scrub(valueAt(position))
        background: Item {
            id: track
            objectName: "progressTrack"
            x: slider.handle.width / 2
            y: (slider.height - height) / 2
            height: ui.layout.thickness
            width: Math.max(0, slider.availableWidth - slider.handle.width)

            // Match PlayerSliderCell's cutouts. Only the track is clipped, so the
            // thumb, bookmarks and pointer target remain continuous across gaps.
            readonly property var runs: piecesFor(strip.preview ? [] : segments.ranges, strip.duration, width)
            function piecesFor(segmentsToDraw, duration, length) {
                const ranges = []
                if (length <= 0 || duration <= 0) return []
                for (const r of segmentsToDraw) {
                    if (!(r.start >= 0 && r.end > r.start && r.end <= duration)) continue
                    // Use the same thumb travel as hover and seek, without padding the time range.
                    const start = length * r.start / duration
                    const end = length * r.end / duration
                    const last = ranges[ranges.length - 1]
                    if (last && start <= last.end) last.end = Math.max(last.end, end)
                    else ranges.push({start, end})
                }
                const pieces = []
                let left = 0
                for (const r of ranges) {
                    // Fit two cuts and a dash inside even a short opening. Longer
                    // intervals keep the four-point rhythm and a leading dash.
                    const span = r.end - r.start
                    const gap = Math.min(4, span / 3)
                    const inset = Math.min(4, Math.max(0, (span - 12) / 2))
                    const cuts = Math.max(2, Math.floor(span / 8))
                    for (let i = 0; i < cuts; ++i) {
                        const cut = r.start + inset + i * 2 * gap
                        if (cut > left) pieces.push({x: left, width: cut - left})
                        left = Math.min(r.end, cut + gap)
                    }
                }
                if (left < length) pieces.push({x: left, width: length - left})
                return pieces
            }
            Repeater {
                model: track.runs
                Item {
                    required property var modelData
                    x: modelData.x; width: modelData.width; height: track.height
                    clip: width < track.width
                    Rectangle {
                        x: -parent.x; width: track.width; height: track.height
                        radius: height / 2; color: ui.track
                        border.color: slider.visualFocus ? strip.accent : "transparent"
                        Rectangle {
                            width: track.width * slider.visualPosition; height: track.height
                            radius: height / 2; color: strip.accent
                        }
                    }
                }
            }
            // The passage stands out from the played part of the track, which is already accent.
            Rectangle {
                objectName: "loopBand"
                visible: strip.showsLoop && abLoop.looping
                x: track.width * abLoop.start / slider.to
                width: Math.max(2, track.width * (abLoop.end - abLoop.start) / slider.to)
                y: -3; height: track.height + 6; radius: 2
                color: strip.accent; opacity: .35
            }
            component LoopBar: Rectangle {
                required property real time
                x: track.width * time / slider.to - 1
                y: -4; width: 2; height: track.height + 8
                color: strip.accent
            }
            LoopBar { objectName: "loopStartMarker"; visible: strip.showsLoop; time: Math.max(0, abLoop.start) }
            LoopBar { objectName: "loopEndMarker"; visible: strip.showsLoop && abLoop.looping; time: Math.max(0, abLoop.end) }
        }
        handle: Rectangle {
            x: slider.visualPosition * (slider.availableWidth - width)
            y: (slider.height - height) / 2
            width: Math.max(10, slider.background.height + 4); height: width; radius: width / 2; color: strip.accent
        }
        Repeater {
            model: strip.preview ? [] : nav.bookmarks
            Glyph {
                required property var modelData
                objectName: "bookmarkMarker"
                symbol: "bookmark"; ink: "#fff"
                width: 12; height: 12
                visible: modelData.time <= slider.to
                y: (slider.height - height) / 2 - 9
                x: track.x + track.width * modelData.time / slider.to - width / 2
            }
        }
        // Each end of a running loop takes presses near its bar. Ends closer than a grip
        // split the space between them at the middle of the passage.
        component LoopGrip: MouseArea {
            id: grip
            required property bool atEnd
            readonly property real bar: track.x + track.width * (atEnd ? abLoop.end : abLoop.start) / slider.to
            readonly property real middle: track.x + track.width * (abLoop.start + abLoop.end) / 2 / slider.to
            property real pressX: 0
            x: atEnd ? Math.max(bar - 6, middle) : bar - 6
            width: atEnd ? bar + 6 - x : Math.min(bar + 6, middle) - x
            height: slider.height; z: 2
            visible: strip.showsLoop && abLoop.looping
            cursorShape: Qt.SizeHorCursor
            preventStealing: true
            onPressed: mouse => {
                pressX = mapToItem(slider, mouse.x, 0).x
                abLoop.grab(atEnd)
            }
            onPositionChanged: mouse => { if (pressed) abLoop.drag(mapToItem(slider, mouse.x, 0).x - pressX) }
            onReleased: abLoop.finishAdjust()
            onCanceled: abLoop.finishAdjust()
            // The end's time stays in view while it moves.
            Rectangle {
                objectName: grip.atEnd ? "loopEndTime" : "loopStartTime"
                visible: grip.pressed
                x: grip.bar - grip.x - width / 2
                y: -height - 4
                width: dragTime.implicitWidth + 16; height: 24
                radius: 6; color: ui.panel; border.color: ui.border
                Text {
                    id: dragTime
                    anchors.centerIn: parent
                    color: ui.text; font.pixelSize: 11
                    text: (grip.atEnd ? qsTr("Loop end") : qsTr("Loop start")) + " · "
                          + nav.timestamp(grip.atEnd ? abLoop.end : abLoop.start, true)
                }
            }
        }
        LoopGrip { id: startGrip; objectName: "loopStartHandle"; atEnd: false }
        LoopGrip { id: endGrip; objectName: "loopEndHandle"; atEnd: true }
        HoverHandler {
            id: hover
            readonly property bool wantsImage: hovered && prefs.previews && slider.enabled
            readonly property real second: slider.valueAt(Math.max(0, Math.min(1,
                (point.position.x - slider.handle.width / 2) / Math.max(1, slider.width - slider.handle.width))))
            onSecondChanged: if (wantsImage) playback.requestPreview(second)
            onWantsImageChanged: {
                if (wantsImage) playback.requestPreview(second)
                else playback.clearPreview()
            }
        }
        Rectangle {
            visible: hover.hovered && slider.enabled && !startGrip.pressed && !endGrip.pressed
            x: Math.max(-slider.x, Math.min(strip.width - slider.x - width, hover.point.position.x - width / 2))
            y: -height - 4
            width: Math.min(strip.width, 192)
            height: (picture.visible ? Math.round(width * 9 / 16) + 26 : 24) + (chapter.visible ? 16 : 0)
            radius: 6; color: ui.panel; border.color: ui.border
            Image {
                id: picture; objectName: "previewImage"
                visible: hover.wantsImage && status === Image.Ready
                anchors { fill: parent; margins: 3; bottomMargin: chapter.visible ? 39 : 23 }
                source: playback.preview; cache: false; fillMode: Image.PreserveAspectFit
            }
            Text {
                objectName: "previewTime"
                anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: chapter.visible ? 21 : 5 }
                color: ui.text; font.pixelSize: 11
                readonly property var segment: segments.ranges.find(r => hover.second >= r.start && hover.second < r.end)
                readonly property bool approximate: playback.previewApproximate ||
                                                    playback.previewUsec !== Math.round(hover.second * 1000000)
                readonly property bool looped: abLoop.looping && hover.second >= abLoop.start && hover.second <= abLoop.end
                text: (looped ? qsTr("Loop") + " · " : "") + (segment ? segment.name + " · " : "") + (picture.visible && approximate ? "≈ " : "") + strip.clock(hover.second)
            }
            Text {
                id: chapter
                objectName: "previewChapter"
                anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 5 }
                width: parent.width - 12; visible: width > 60 && text.length > 0
                color: ui.muted; font.pixelSize: 11
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                text: hover.hovered && nav.chapters.length ? nav.chapterTitle(hover.second) : ""
            }
        }
    }
}
