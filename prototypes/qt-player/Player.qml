import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic
import PlayerPrototype 1.0

Rectangle {
    id: root
    color: "#10191d"
    property bool compact: false
    property bool showEpisodes: false
    readonly property bool loaded: playback.duration > 0
    readonly property color accent: "#a8d4e0"
    readonly property bool fullscreen: !compact && Window.window && Window.window.visibility === Window.FullScreen
    property bool activePointer: true
    function showControls() {
        activePointer = true
        if (fullscreen) idle.restart()
    }
    onFullscreenChanged: showControls()
    onCompactChanged: {
        showEpisodes = false
        tools.close()
    }
    Timer { id: idle; interval: 2200; onTriggered: root.activePointer = false }
    HoverHandler { onPointChanged: root.showControls() }
    DropArea {
        anchors.fill: parent
        onDropped: drop => {
            if (drop.hasUrls && drop.urls.length === 1)
                playback.openDroppedFile(drop.urls[0])
        }
    }

    VideoSurface {
        id: video; objectName: "video"; player: playback
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: root.height - (root.fullscreen ? 0 : rail.height)
        TapHandler {
            enabled: root.loaded && !root.compact
            onDoubleTapped: shell.toggleFullscreen()
        }
    }
    Button {
        anchors.centerIn: video
        visible: !root.loaded
        text: qsTr("Open file")
        onClicked: playback.chooseFile()
    }
    Text {
        visible: playback.error.length > 0
        anchors { top: parent.top; topMargin: 12; horizontalCenter: parent.horizontalCenter }
        width: parent.width - 24
        text: playback.error; color: "#fff"; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
    }
    Episodes {
        id: episodes
        visible: root.showEpisodes && !root.compact
        anchors { left: parent.left; top: parent.top; bottom: rail.top; margins: 10 }
        accent: root.accent
    }
    TapHandler {
        enabled: root.showEpisodes
        onTapped: event => {
            const p = event.position
            if (!episodes.contains(episodes.mapFromItem(root, p)) &&
                !episodesButton.contains(episodesButton.mapFromItem(root, p)))
                root.showEpisodes = false
        }
    }
    Rectangle {
        id: rail
        objectName: "rail"
        // Match the default ControllerRail budget: six transport buttons, five tools.
        readonly property int transportWidth: 5 * 32 + 38
        readonly property int toolsWidth: 5 * 32
        readonly property bool stacked: !root.compact && width < transportWidth + toolsWidth + 180
        readonly property bool overflow: !root.compact && width < transportWidth + toolsWidth + 40
        readonly property bool expanded: !root.fullscreen || root.activePointer || hover.hovered ||
                                         root.showEpisodes || tools.visible || playback.paused || !root.loaded
        opacity: expanded ? 1 : 0
        visible: opacity > 0
        enabled: root.loaded && expanded
        Behavior on opacity { NumberAnimation { duration: 160 } }
        HoverHandler { id: hover }
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
        height: stacked ? 78 : 48
        color: "#182126"
        Rectangle { width: parent.width; height: 1; color: "#354046" }
        Row {
            id: transport
            x: 10
            y: rail.height - 43
            height: 38
            IconButton {
                id: episodesButton; objectName: "episodesButton"
                y: 3; symbol: "episodes"; label: qsTr("Episodes"); visible: !root.compact
                selected: root.showEpisodes; onClicked: root.showEpisodes = !root.showEpisodes
            }
            IconButton {
                objectName: "previous"
                y: 3; symbol: "previous"; label: qsTr("Previous file"); visible: !root.compact
                enabled: playback.episode > 0; onClicked: playback.stepEpisode(-1)
            }
            IconButton {
                objectName: "back"
                y: 3; symbol: "back"; label: qsTr("Back 10 seconds"); visible: !root.compact
                onClicked: playback.skip(-10)
            }
            IconButton {
                objectName: "play"
                width: 38; height: 38; symbol: playback.paused ? "play" : "pause"
                label: playback.paused ? qsTr("Play") : qsTr("Pause")
                selected: true; onClicked: playback.togglePause()
            }
            IconButton {
                objectName: "forward"
                y: 3; symbol: "forward"; label: qsTr("Forward 10 seconds"); visible: !root.compact
                onClicked: playback.skip(10)
            }
            IconButton {
                objectName: "next"
                y: 3; symbol: "next"; label: qsTr("Next file"); visible: !root.compact
                enabled: playback.episode + 1 < playback.episodes.length
                onClicked: playback.stepEpisode(1)
            }
        }
        Row {
            id: utility
            anchors { right: parent.right; rightMargin: 10 }
            y: transport.y + 3
            component Tool: IconButton {
                property string page: symbol
                visible: !root.compact && !rail.overflow
                selected: tools.visible && tools.page === page
                onClicked: tools.show(page)
            }
            Tool {
                objectName: "volumeButton"
                symbol: playback.volume ? "volume" : "muted"; label: qsTr("Volume")
                page: "volume"
            }
            Tool { objectName: "audioButton"; symbol: "audio"; label: qsTr("Audio tracks"); enabled: playback.audioTracks.length > 0 }
            Tool { objectName: "ccButton"; symbol: "cc"; label: qsTr("Subtitles") }
            IconButton {
                objectName: "pipButton"; symbol: "pip"; visible: !rail.overflow
                label: root.compact ? qsTr("Restore window") : qsTr("Picture in picture")
                selected: root.compact; onClicked: shell.togglePip()
            }
            IconButton {
                objectName: "fullButton"; symbol: "full"; visible: !root.compact && !rail.overflow
                label: root.fullscreen ? qsTr("Exit full screen") : qsTr("Full screen")
                onClicked: shell.toggleFullscreen()
            }
            Tool { objectName: "more"; symbol: "more"; label: qsTr("More controls"); visible: rail.overflow }
        }
        Timeline {
            id: strip
            accent: root.accent
            x: rail.stacked ? 10 : transport.x + transport.width + 10
            y: rail.stacked ? 4 : transport.y + 3
            width: (rail.stacked ? rail.width : utility.x) - x - 10
            height: 32
        }
    }
    Tools {
        id: tools
        objectName: "tools"
        accent: root.accent
        x: root.width - width - 10
        y: Math.max(10, rail.y - height - 4)
    }
    PipHandles {
        anchors.fill: parent
        visible: root.compact
        videoHeight: video.height
    }
    FeedbackCard {
        id: feedback
        objectName: "feedback"
        compact: root.compact
        accent: root.accent
        Connections {
            target: playback
            function onMediaChanging() { feedback.dismiss() }
            function onIndicatorRequested(symbol, text, progress) {
                feedback.show(symbol, text, progress)
            }
            function onSeekRequested(target, forward) {
                feedback.show(forward ? "skipForward" : "skipBack",
                              strip.clock(target) + " / " + strip.clock(playback.duration),
                              target / playback.duration)
            }
        }
    }
    Shortcut {
        sequence: "Escape"; enabled: !tools.visible
        onActivated: { if (root.showEpisodes) root.showEpisodes = false; else shell.restore() }
    }
    Shortcut { sequences: [StandardKey.Open]; onActivated: playback.chooseFile() }
    Shortcut { sequence: "Ctrl+E"; enabled: root.loaded && !root.compact; onActivated: root.showEpisodes = !root.showEpisodes }
    Shortcut { objectName: "togglePlayback"; sequence: "Space"; enabled: root.loaded; onActivated: playback.togglePause() }
    Shortcut { sequence: "Left"; onActivated: playback.skip(-10) }
    Shortcut { sequence: "Right"; onActivated: playback.skip(10) }
    Shortcut { sequence: "Shift+Left"; onActivated: playback.skip(-5) }
    Shortcut { sequence: "Shift+Right"; onActivated: playback.skip(5) }
    Shortcut { sequence: "Up"; enabled: root.loaded; onActivated: playback.volume += 5 }
    Shortcut { sequence: "Down"; enabled: root.loaded; onActivated: playback.volume -= 5 }
    Shortcut { sequence: "M"; enabled: root.loaded; onActivated: playback.toggleMute() }
    Shortcut { sequence: "P"; onActivated: playback.stepEpisode(-1) }
    Shortcut { sequence: "N"; onActivated: playback.stepEpisode(1) }
    Shortcut { sequence: "A"; onActivated: playback.cycleTrack(true) }
    Shortcut { sequence: "S"; onActivated: playback.cycleTrack(false) }
    Shortcut { sequence: "["; onActivated: playback.setDelay(false, playback.subtitleDelay - 0.1) }
    Shortcut { sequence: "]"; onActivated: playback.setDelay(false, playback.subtitleDelay + 0.1) }
    Shortcut { sequence: "Shift+["; onActivated: playback.setDelay(true, playback.audioDelay - 0.1) }
    Shortcut { sequence: "Shift+]"; onActivated: playback.setDelay(true, playback.audioDelay + 0.1) }
    Shortcut { sequence: "Ctrl+Alt+P"; enabled: root.loaded; onActivated: shell.togglePip() }
    Shortcut { sequences: ["F", "Ctrl+F"]; onActivated: shell.toggleFullscreen() }
}
