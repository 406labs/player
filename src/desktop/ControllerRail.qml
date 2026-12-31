import QtQuick

Rectangle {
    id: rail
    property bool preview: false
    property var host
    property var tools
    readonly property bool compact: !preview && host.compact
    readonly property int skipSeconds: !preview && shell.shiftHeld ? 5 : 10
    readonly property var options: ui.layout
    readonly property int side: compact ? 32 : ui.buttonSize
    readonly property int gap: compact ? 0 : options.gap
    readonly property int toolCount: [options.volume,options.audio,options.cc,options.pip,options.full].filter(Boolean).length
    readonly property int toolsWidth: toolCount * side + Math.max(0, toolCount - 1) * gap
    readonly property bool stacked: stacks(width)
    readonly property bool overflow: !compact && toolCount > 0 && width < transport.width + toolsWidth + 40
    readonly property bool dragging: strip.dragging
    readonly property alias episodesControl: episodesButton
    // Picture in picture shows the buttons Settings allows once the window is wide enough
    // for them. The episodes pane and full screen need the full window, so they stay off.
    function fits(minimum) { return !compact || width >= minimum }
    function clock(t) { return strip.clock(t) }
    // How the buttons fit another width, such as the one without a panel beside them.
    function buttonSpacing(available) { return Math.min(gap, Math.max(0, (available - 36 - 7 * side) / 5)) }
    function stacks(available) {
        const wider = (transport.visibleChildren.length - 1) * (buttonSpacing(available) - transport.spacing)
        return !compact && (options.arrangement === 1 || available < transport.width + wider + toolsWidth + 180)
    }
    function heightAt(available) { return compact ? 48 : Math.max(options.height, side + (stacks(available) ? 46 : 16)) }
    height: heightAt(width)
    color: compact ? Qt.rgba(ui.background.r,ui.background.g,ui.background.b,.86) : ui.background
    Rectangle { width: parent.width; height: 1; color: ui.border }
    // The bar can float over the picture, where the wheel changes the volume. Keep it here.
    MouseArea {
        anchors.fill: parent
        z: -1
        enabled: !rail.preview
        acceptedButtons: Qt.NoButton
        onWheel: event => event.accepted = true
    }
    component ControlButton: IconButton {
        width: rail.side; height: width
        anchors.verticalCenter: parent.verticalCenter
    }
    Row {
        id: transport
        x: 10
        spacing: rail.buttonSpacing(rail.width)
        y: (rail.height - height + (rail.stacked ? 30 : 0)) / 2
        height: rail.side + 6
        ControlButton {
            id: episodesButton; objectName: "episodesButton"
            symbol: "episodes"; label: qsTr("Episodes and chapters"); visible: !rail.compact && rail.options.episodes
            selected: !rail.preview && host.showEpisodes; onClicked: host.showEpisodes = !host.showEpisodes
        }
        ControlButton {
            objectName: "previous"
            symbol: "previous"; label: qsTr("Previous file"); visible: rail.options.previous && rail.fits(520)
            enabled: rail.preview || playback.hasPrevious; onClicked: playback.stepEpisode(-1)
        }
        ControlButton {
            objectName: "back"
            symbol: "back" + rail.skipSeconds; label: qsTr("Back %1 seconds").arg(rail.skipSeconds)
            visible: rail.options.skip && rail.fits(320)
            onClicked: playback.skip(-rail.skipSeconds)
        }
        ControlButton {
            objectName: "play"
            width: rail.side + 6; symbol: rail.preview || playback.paused ? "play" : "pause"
            label: playback.paused ? qsTr("Play") : qsTr("Pause")
            selected: true; onClicked: playback.togglePause()
        }
        ControlButton {
            objectName: "forward"
            symbol: "forward" + rail.skipSeconds; label: qsTr("Forward %1 seconds").arg(rail.skipSeconds)
            visible: rail.options.skip && rail.fits(320)
            onClicked: playback.skip(rail.skipSeconds)
        }
        ControlButton {
            objectName: "next"
            symbol: "next"; label: qsTr("Next file"); visible: rail.options.previous && rail.fits(520)
            enabled: rail.preview || playback.hasNext
            onClicked: playback.stepEpisode(1)
        }
    }
    Row {
        id: utility
        anchors { right: parent.right; rightMargin: 10 }
        y: transport.y + 3; height: rail.side; spacing: rail.gap
        component Tool: ControlButton {
            property string page: symbol
            visible: !rail.overflow && rail.options[page] && rail.fits(440)
            selected: !rail.preview && rail.tools.visible && rail.tools.page === page
            onClicked: rail.tools.show(page)
        }
        Tool {
            objectName: "volumeButton"
            visible: !rail.overflow && rail.options.volume && rail.fits(250)
            symbol: rail.preview || playback.volume ? "volume" : "muted"; label: qsTr("Volume")
            page: "volume"
        }
        Tool { objectName: "audioButton"; symbol: "audio"; label: qsTr("Audio tracks"); enabled: rail.preview || playback.audioTracks.length > 0 }
        Tool { objectName: "ccButton"; symbol: "cc"; label: qsTr("Subtitles") }
        ControlButton {
            objectName: "pipButton"; symbol: "pip"; visible: !rail.overflow && (rail.compact || rail.options.pip)
            enabled: rail.preview || rail.compact || playback.hasVideo || playback.audioOnly
            label: rail.compact ? qsTr("Restore window") : playback.audioOnly ? qsTr("Mini player") : qsTr("Picture in picture")
            selected: rail.compact; onClicked: shell.toggleCompact()
        }
        ControlButton {
            objectName: "fullButton"; symbol: "full"; visible: !rail.compact && !rail.overflow && rail.options.full
            label: !rail.preview && host.fullscreen ? qsTr("Exit full screen") : qsTr("Full screen")
            onClicked: shell.toggleFullscreen()
        }
        Tool { objectName: "more"; symbol: "more"; label: qsTr("More controls"); visible: rail.overflow }
    }
    Timeline {
        id: strip
        preview: rail.preview
        remaining: rail.compact
        accent: ui.accent
        x: rail.stacked ? 10 : transport.x + transport.width + 10
        y: rail.stacked ? 4 : (rail.height - height) / 2
        width: (rail.stacked ? rail.width : utility.x) - x - 10
        height: 32
    }
}
