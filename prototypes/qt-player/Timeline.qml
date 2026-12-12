import QtQuick
import QtQuick.Controls.Basic

Item {
    id: strip
    property bool preview: false
    readonly property int display: remaining ? 0 : ui.layout.time
    readonly property real duration: preview ? 236 : playback.duration
    property bool remaining: false
    readonly property bool dragging: slider.pressed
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
        background: Rectangle {
            y: (slider.height - height) / 2
            height: strip.remaining ? 8 : ui.layout.thickness
            width: slider.availableWidth
            radius: 4
            color: ui.track
            border.color: slider.visualFocus ? strip.accent : "transparent"
            Rectangle {
                height: parent.height
                width: parent.width * slider.visualPosition
                radius: 4
                color: strip.accent
            }
        }
        handle: Rectangle {
            x: slider.visualPosition * (slider.availableWidth - width)
            y: (slider.height - height) / 2
            width: Math.max(10, slider.background.height + 4); height: width; radius: width / 2; color: strip.accent
        }
        Repeater {
            model: strip.preview ? [] : segments.ranges
            Item {
                required property var modelData
                x: slider.width * modelData.start / slider.to
                width: slider.width * (modelData.end - modelData.start) / slider.to
                y: slider.height / 2 + slider.background.height / 2 + 2; height: 2
                clip: true
                Repeater {
                    model: Math.ceil(parent.width / 6)
                    Rectangle { required property int index; x: index * 6; width: 4; height: 2; color: ui.ink }
                }
            }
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
                x: (slider.availableWidth - width) * modelData.time / slider.to
            }
        }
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
            visible: hover.hovered && slider.enabled
            x: Math.max(-slider.x, Math.min(strip.width - slider.x - width, hover.point.position.x - width / 2))
            y: -height - 4
            width: Math.min(strip.width, 192)
            height: (picture.visible ? Math.round(width * 9 / 16) + 26 : 24) + (chapter.visible ? 16 : 0)
            radius: 6; color: "#191f23"; border.color: "#53656c"
            Image {
                id: picture; objectName: "previewImage"
                visible: hover.wantsImage && status === Image.Ready
                anchors { fill: parent; margins: 3; bottomMargin: chapter.visible ? 39 : 23 }
                source: playback.preview; cache: false; fillMode: Image.PreserveAspectFit
            }
            Text {
                anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: chapter.visible ? 21 : 5 }
                color: "#fff"; font.pixelSize: 11
                readonly property var segment: segments.ranges.find(r => hover.second >= r.start && hover.second < r.end)
                readonly property bool approximate: playback.previewApproximate ||
                                                    playback.previewUsec !== Math.round(hover.second * 1000000)
                text: (segment ? segment.name + " · " : "") + (picture.visible && approximate ? "≈ " : "") + strip.clock(hover.second)
            }
            Text {
                id: chapter
                objectName: "previewChapter"
                anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 5 }
                width: parent.width - 12; visible: width > 60 && text.length > 0
                color: "#bccacf"; font.pixelSize: 11
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                text: hover.hovered && nav.chapters.length ? nav.chapterTitle(hover.second) : ""
            }
        }
    }
}
