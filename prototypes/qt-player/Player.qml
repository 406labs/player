import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic
import PlayerPrototype 1.0

Rectangle {
    id: root
    color: "#10191d"
    property bool compact: false
    property bool showEpisodes: false
    onShowEpisodesChanged: if (showEpisodes) feedback.dismiss()
    readonly property bool loaded: playback.loaded
    readonly property bool modalOpen: navigation.visible || settings.visible || actions.visible || help.visible
    readonly property bool canControl: loaded && !episodes.editing && !modalOpen && !next.visible
    readonly property bool canStep: canControl || next.visible
    readonly property color accent: "#a8d4e0"
    readonly property bool fullscreen: !compact && Window.window && Window.window.visibility === Window.FullScreen
    property bool activePointer: true
    function showControls() {
        activePointer = true
        if (fullscreen || compact) idle.restart()
    }
    onFullscreenChanged: showControls()
    onCompactChanged: {
        showControls()
        showEpisodes = false
        tools.close()
    }
    Timer { id: idle; interval: 3000; onTriggered: root.activePointer = false }
    HoverHandler {
        onPointChanged: root.showControls()
        cursorShape: root.fullscreen && root.loaded && !rail.expanded && !next.visible ? Qt.BlankCursor : undefined
    }
    DropArea {
        id: dropTarget
        anchors.fill: parent
        onDropped: drop => {
            if (drop.hasUrls && drop.urls.length === 1)
                playback.openDroppedFile(drop.urls[0])
        }
    }
    Rectangle {
        anchors.fill: parent; anchors.margins: 6; z: 10; radius: 10
        visible: dropTarget.containsDrag; color: "#222b6573"; border.color: root.accent; border.width: 2
    }

    VideoSurface {
        id: video; objectName: "video"; player: playback
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: root.height - (root.fullscreen || root.compact ? 0 : rail.height)
        TapHandler {
            enabled: root.loaded && !root.compact
            onDoubleTapped: shell.toggleFullscreen()
        }
        TapHandler {
            enabled: root.loaded && !root.compact
            acceptedButtons: Qt.RightButton
            onTapped: actions.popup()
        }
    }
    History {
        id: home
        anchors.fill: parent
        visible: !root.loaded && playback.title.length === 0
        accent: root.accent
        onPlayFile: path => playback.open(path)
        onSettingsRequested: settings.open()
    }
    Rectangle {
        visible: playback.error.length > 0
        z: 5
        anchors { top: parent.top; topMargin: 12; horizontalCenter: parent.horizontalCenter }
        width: Math.min(480, parent.width - 24)
        height: Math.max(44, message.implicitHeight + 20)
        color: "#45262a"; radius: 8
        Text {
            id: message
            anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
            width: parent.width - 58; textFormat: Text.PlainText
            text: playback.error; color: "#fff"; wrapMode: Text.Wrap
        }
        Button {
            anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
            width: 32; height: 32; text: "×"; Accessible.name: qsTr("Dismiss error")
            onClicked: playback.dismissError()
        }
    }
    Episodes {
        id: episodes
        visible: root.showEpisodes && !root.compact
        onCloseRequested: root.showEpisodes = false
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
        readonly property bool expanded: (!root.fullscreen && !root.compact) || root.activePointer || hover.hovered ||
                                         root.showEpisodes || tools.visible || root.modalOpen || strip.dragging
        opacity: expanded ? 1 : 0
        visible: root.loaded && opacity > 0
        enabled: root.loaded && expanded
        Behavior on opacity { NumberAnimation { duration: 160 } }
        HoverHandler { id: hover }
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
        height: stacked ? 78 : 48
        color: root.compact ? "#d9182126" : "#182126"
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
                y: 3; symbol: "back"; label: qsTr("Back 10 seconds"); visible: !root.compact || root.width >= 320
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
                y: 3; symbol: "forward"; label: qsTr("Forward 10 seconds"); visible: !root.compact || root.width >= 320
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
                visible: !rail.overflow && (!root.compact || root.width >= 250)
                symbol: playback.volume ? "volume" : "muted"; label: qsTr("Volume")
                page: "volume"
            }
            Tool { objectName: "audioButton"; symbol: "audio"; label: qsTr("Audio tracks"); enabled: playback.audioTracks.length > 0 }
            Tool { objectName: "ccButton"; symbol: "cc"; label: qsTr("Subtitles") }
            IconButton {
                objectName: "pipButton"; symbol: "pip"; visible: !rail.overflow
                enabled: root.compact || playback.hasVideo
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
            remaining: root.compact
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
        videoHeight: video.height - (rail.visible ? rail.height : 0)
    }
    Menu {
        id: actions
        MenuItem { text: qsTr("Open file…"); onTriggered: playback.chooseFile() }
        MenuItem { text: qsTr("Playback history"); onTriggered: playback.showHistory() }
        MenuItem { text: qsTr("Episodes"); onTriggered: root.showEpisodes = !root.showEpisodes }
        MenuItem { text: qsTr("Jump to time, chapters and bookmarks…"); onTriggered: navigation.show() }
        MenuItem { text: qsTr("Open subtitle file…"); onTriggered: playback.chooseSubtitles() }
        MenuSeparator {}
        MenuItem { text: qsTr("Settings…"); onTriggered: settings.open() }
        MenuItem { text: qsTr("Keyboard shortcuts"); onTriggered: help.open() }
    }
    Shortcuts { id: help; accent: root.accent }
    Navigation { id: navigation; shortcutsEnabled: root.canControl; accent: root.accent }
    Preferences { id: settings; accent: root.accent }
    Popup {
        id: next
        objectName: "nextPrompt"
        anchors.centerIn: parent
        width: Math.min(root.width - 16, 396)
        padding: 16
        modal: true; focus: true
        closePolicy: Popup.NoAutoClose
        component Decision: Button {
            property bool primary: false
            horizontalPadding: 10; implicitHeight: 34
            background: Rectangle {
                radius: 7
                color: parent.primary ? root.accent : parent.hovered ? "#3c5058" : "#2a3b42"
                border.color: parent.visualFocus ? "white" : "transparent"
            }
            contentItem: Text {
                text: parent.text; font.pixelSize: 12; font.weight: Font.DemiBold
                color: parent.primary ? "#112328" : "#eff5f7"
                verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter
            }
        }
        background: Rectangle { radius: 12; color: "#1a252b"; border.color: "#42535c" }
        contentItem: Column {
            spacing: 8
            Text { text: qsTr("Load the next file?"); font.pixelSize: 17; font.bold: true; color: "white" }
            Text {
                width: parent.width; text: playback.nextFile; elide: Text.ElideMiddle
                color: root.accent; textFormat: Text.PlainText
            }
            CheckBox {
                id: remember; text: qsTr("Remember this decision")
                palette.windowText: "white"; palette.text: "white"
            }
            Row {
                spacing: 8
                anchors.right: parent.right
                Decision { text: qsTr("Back to history"); onClicked: playback.respondToNext(false, remember.checked) }
                Decision { text: qsTr("Load next"); primary: true; onClicked: playback.respondToNext(true, remember.checked) }
            }
        }
        Connections {
            target: playback
            function onCompletionChanged() {
                if (!playback.nextFile) { next.close(); return }
                tools.close()
                remember.checked = false
                next.open()
            }
        }
    }
    FeedbackCard {
        id: feedback
        objectName: "feedback"
        leftInset: episodes.visible ? episodes.x + episodes.width : 0
        compact: root.compact
        accent: root.accent
        Connections {
            target: playback
            function onMediaChanging() {
                feedback.dismiss()
                tools.close()
                root.showEpisodes = false
                navigation.close()
            }
            function onIndicatorRequested(symbol, text, progress) {
                feedback.show(symbol, text, progress)
            }
            function onSeekRequested(target, forward) {
                feedback.show(forward ? "skipForward" : "skipBack",
                              strip.clock(target) + " / " + strip.clock(playback.duration),
                              target / playback.duration, nav.chapterTitle(target))
            }
        }
    }
    Binding {
        target: prefs; property: "clearance"
        value: (root.fullscreen || root.compact) && rail.visible && root.height > 0 ? (rail.height + 8) * 100 / root.height : 0
    }
    Shortcut {
        sequence: "Escape"; enabled: !tools.visible && !root.modalOpen
        onActivated: {
            if (next.visible) playback.respondToNext(false, remember.checked)
            else if (root.showEpisodes) root.showEpisodes = false
            else shell.restore()
        }
    }
    Shortcut { sequences: ["Return", "Enter"]; enabled: next.visible; onActivated: playback.respondToNext(true, remember.checked) }
    Shortcut { sequences: [StandardKey.Open]; enabled: !root.modalOpen && !next.visible; onActivated: playback.chooseFile() }
    Shortcut { sequence: "Ctrl+Shift+O"; enabled: root.canControl; onActivated: playback.chooseSubtitles() }
    Shortcut { sequence: "Ctrl+Shift+H"; enabled: root.canControl; onActivated: playback.showHistory() }
    Shortcut { sequence: "Ctrl+R"; enabled: root.canControl; onActivated: playback.reveal() }
    Shortcut { sequence: "Ctrl+,"; enabled: !root.modalOpen && !next.visible; onActivated: settings.open() }
    Shortcut { sequence: "Ctrl+/"; enabled: !root.modalOpen && !next.visible; onActivated: help.open() }
    Shortcut { sequence: "Ctrl+W"; enabled: !root.modalOpen; onActivated: root.Window.window.close() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+E"; enabled: root.loaded && !root.compact && !root.modalOpen && !next.visible; onActivated: root.showEpisodes = !root.showEpisodes }
    Shortcut { objectName: "togglePlayback"; sequences: ["Space", "F8"]; enabled: root.canControl; onActivated: playback.togglePause() }
    Shortcut { sequence: "Left"; enabled: root.canControl; onActivated: playback.skip(-10) }
    Shortcut { sequence: "Right"; enabled: root.canControl; onActivated: playback.skip(10) }
    Shortcut { sequence: "Shift+Left"; enabled: root.canControl; onActivated: playback.skip(-5) }
    Shortcut { sequence: "Shift+Right"; enabled: root.canControl; onActivated: playback.skip(5) }
    Shortcut { sequence: "Up"; enabled: root.canControl; onActivated: playback.volume += 5 }
    Shortcut { sequence: "Down"; enabled: root.canControl; onActivated: playback.volume -= 5 }
    Shortcut { sequence: "M"; enabled: root.canControl; onActivated: playback.toggleMute() }
    Shortcut { sequences: ["P", "F7"]; enabled: root.canStep; onActivated: playback.stepEpisode(-1) }
    Shortcut { sequences: ["N", "F9"]; enabled: root.canStep; onActivated: playback.stepEpisode(1) }
    Shortcut { sequence: "A"; enabled: root.canControl; onActivated: playback.cycleTrack(true) }
    Shortcut { sequence: "S"; enabled: root.canControl; onActivated: playback.cycleTrack(false) }
    Shortcut { sequence: "["; enabled: root.canControl; onActivated: playback.setDelay(false, playback.subtitleDelay - 0.1) }
    Shortcut { sequence: "]"; enabled: root.canControl; onActivated: playback.setDelay(false, playback.subtitleDelay + 0.1) }
    Shortcut { sequence: "Shift+["; enabled: root.canControl; onActivated: playback.setDelay(true, playback.audioDelay - 0.1) }
    Shortcut { sequence: "Shift+]"; enabled: root.canControl; onActivated: playback.setDelay(true, playback.audioDelay + 0.1) }
    Shortcut { sequence: "Ctrl+Alt+P"; enabled: root.canControl && playback.hasVideo; onActivated: shell.togglePip() }
    Shortcut { sequences: ["F", "Ctrl+F", "Meta+Ctrl+F"]; enabled: root.canControl; onActivated: shell.toggleFullscreen() }
}
