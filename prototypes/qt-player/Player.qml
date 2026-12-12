import QtQuick
import QtQuick.Controls.Basic
import PlayerPrototype 1.0

Rectangle {
    id: root
    color: "#10191d"
    property bool compact: false
    readonly property color accent: "#a8d4e0"
    readonly property color surface: "#152126"
    function clock(t) {
        let n = Math.max(0, Math.floor(t))
        return Math.floor(n / 60) + ":" + (n % 60).toString().padStart(2, "0")
    }

    VideoSurface {
        id: video; player: playback
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: rail.top }
    }
    Button {
        anchors.centerIn: video
        visible: !playback.title && !playback.error
        text: qsTr("Open file"); onClicked: playback.chooseFile()
    }
    Rectangle {
        visible: playback.error.length > 0
        anchors.centerIn: video; width: Math.min(parent.width - 24, errorText.implicitWidth + 24)
        height: errorText.height + 20; radius: 8; color: root.surface
        Text { id: errorText; width: parent.width - 24; anchors.centerIn: parent; wrapMode: Text.Wrap; color: "#fff"; text: playback.error }
    }
    Rectangle {
        id: rail
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
        height: 46; color: root.surface
        Row {
            id: transport
            anchors { left: parent.left; leftMargin: 9; verticalCenter: parent.verticalCenter }
            spacing: 2
            IconButton { symbol: "open"; label: qsTr("Open file"); visible: !root.compact; onClicked: playback.chooseFile() }
            IconButton { symbol: "back"; label: qsTr("Back 5 seconds"); visible: !root.compact && root.width >= 510; onClicked: playback.seek(playback.position - 5) }
            IconButton { symbol: playback.paused ? "play" : "pause"; label: playback.paused ? qsTr("Play") : qsTr("Pause"); selected: true; enabled: playback.duration > 0; onClicked: playback.togglePause() }
            IconButton { symbol: "forward"; label: qsTr("Forward 5 seconds"); visible: !root.compact && root.width >= 510; onClicked: playback.seek(playback.position + 5) }
        }
        Text {
            id: elapsed
            anchors { left: transport.right; leftMargin: 8; verticalCenter: parent.verticalCenter }
            font.pixelSize: 12; color: "#d7e4e7"; text: root.clock(playback.position)
        }
        Row {
            id: controls
            anchors { right: parent.right; rightMargin: 9; verticalCenter: parent.verticalCenter }
            spacing: 2
            IconButton {
                id: cc; symbol: "cc"; label: qsTr("Subtitles"); visible: !root.compact; enabled: playback.duration > 0
                onClicked: subtitlesMenu.open()
                Menu {
                    id: subtitlesMenu
                    y: -height
                    MenuItem { text: playback.subtitles ? qsTr("Hide subtitles") : qsTr("Show subtitles"); onTriggered: playback.toggleSubtitles() }
                    MenuItem { text: qsTr("Add subtitle file…"); onTriggered: playback.chooseSubtitles() }
                }
            }
            IconButton { objectName: "pipButton"; symbol: "pip"; label: root.compact ? qsTr("Restore window") : qsTr("Picture in picture"); selected: root.compact; onClicked: shell.togglePip() }
            IconButton { objectName: "fullButton"; symbol: "full"; label: qsTr("Fullscreen"); visible: !root.compact; onClicked: shell.toggleFullscreen() }
        }
        Text {
            id: total
            anchors { right: controls.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
            font.pixelSize: 12; color: "#b4c4c8"; text: root.clock(playback.duration)
        }
        Slider {
            id: timeline; objectName: "timeline"; visible: true
            Accessible.name: qsTr("Playback position")
            anchors { left: elapsed.right; right: total.left; leftMargin: 10; rightMargin: 10 }
            anchors.verticalCenter: parent.verticalCenter; height: 36; from: 0; to: Math.max(1, playback.duration); enabled: playback.duration > 0
            value: playback.position; live: false
            onMoved: playback.seek(valueAt(position))
            background: Rectangle {
                x: timeline.leftPadding; y: (timeline.height - height) / 2; height: 4; radius: 2
                width: timeline.availableWidth; color: "#43565e"
                Rectangle { height: parent.height; width: parent.width * timeline.visualPosition; radius: 2; color: root.accent }
            }
            handle: Rectangle {
                x: timeline.leftPadding + timeline.visualPosition * (timeline.availableWidth - width)
                y: (timeline.height - height) / 2; width: 12; height: 12; radius: 6; color: root.accent
            }
            HoverHandler {
                id: hover
                onPointChanged: if (hovered) playback.requestPreview(timeline.valueAt(Math.max(0, Math.min(1, (point.position.x - timeline.leftPadding) / timeline.availableWidth))))
                onHoveredChanged: if (!hovered) playback.clearPreview()
            }
            Rectangle {
                visible: hover.hovered && playback.preview.length > 0
                x: Math.max(0, Math.min(timeline.width - width, hover.point.position.x - width / 2)); y: -height - 4
                width: 156; height: 108; radius: 6; color: root.surface; border.color: "#53656c"
                Image { anchors { fill: parent; margins: 5; bottomMargin: 22 } source: playback.preview; cache: false; fillMode: Image.PreserveAspectFit }
                Text { anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 4 } color: "#fff"; text: root.clock(timeline.valueAt(Math.max(0, Math.min(1, (hover.point.position.x - timeline.leftPadding) / timeline.availableWidth)))) }
            }
        }
    }
    Shortcut { sequence: "Escape"; onActivated: shell.restore() }
    Shortcut { sequence: "Space"; onActivated: playback.togglePause() }
    Shortcut { sequences: [StandardKey.Open]; onActivated: playback.chooseFile() }
    Shortcut { sequence: "Left"; onActivated: playback.seek(playback.position - 5) }
    Shortcut { sequence: "Right"; onActivated: playback.seek(playback.position + 5) }
    Shortcut { sequence: "F"; onActivated: shell.toggleFullscreen() }
}
