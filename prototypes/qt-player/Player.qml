import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic
import PlayerPrototype 1.0

FocusScope {
    id: root
    focus: true
    Rectangle { anchors.fill: parent; color: ui.background }
    property bool compact: false
    property bool showEpisodes: false
    onShowEpisodesChanged: {
        if (showEpisodes) feedback.dismiss()
        else if (loaded) video.forceActiveFocus()
    }
    readonly property bool loaded: playback.loaded
    // An invisible search field can still accept Space and horizontal arrows.
    onLoadedChanged: if (loaded) video.forceActiveFocus()
    readonly property bool modalOpen: home.modalOpen || downloads.visible || navigation.visible || (headless && settings.visible) || actions.visible || help.visible
    readonly property bool canControl: loaded && !episodes.editing && !syncPane.editing && !clipDrawer.editingText && !modalOpen && !next.visible
    readonly property bool canStep: canControl || next.visible
    readonly property color accent: ui.accent
    readonly property bool fullscreen: !compact && shell.fullscreen
    readonly property bool autoHide: loaded && (fullscreen || compact) && !rail.dragging &&
                                     !editingMedia && !showEpisodes && !toolPopup.visible && !modalOpen && !next.visible
    property bool controlsIdle: false
    function showControls() {
        controlsIdle = false
        if (autoHide) idle.restart()
        else idle.stop()
    }
    onAutoHideChanged: showControls()
    Connections {
        target: shell
        enabled: root.autoHide
        function onPointerActivity() { root.showControls() }
    }
    onCompactChanged: {
        showEpisodes = false
        toolPopup.close()
        if (compact) {
            syncPane.close()
            if (clips.editing) clips.toggle()
        }
    }
    Timer { id: idle; interval: 3000; onTriggered: root.controlsIdle = true }
    HoverHandler {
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
        anchors { left: parent.left; right: syncPane.left; top: parent.top }
        height: Math.max(1, (root.fullscreen || root.compact) && !root.editingMedia ? root.height : clipDrawer.y)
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
    readonly property bool editingMedia: syncPane.visible || clips.editing
    onEditingMediaChanged: if (!editingMedia && loaded) video.forceActiveFocus()
    function openSync(visual) {
        if (root.compact) shell.restore()
        if (clips.editing) clips.toggle()
        root.showEpisodes = false
        syncPane.open(visual)
    }
    SubtitleSyncPanel {
        id: syncPane
        objectName: "syncPane"
        visible: false
        anchors { right: parent.right; top: parent.top; bottom: rail.top }
        width: visible ? implicitWidth : 0
    }
    ClipDrawer {
        id: clipDrawer
        objectName: "clipDrawer"
        anchors { left: parent.left; right: parent.right; bottom: rail.top }
        z: 6
        availableHeight: parent.height - rail.height
    }
    Connections {
        target: clips
        function onChanged() {
            if (clips.editing && syncPane.visible) syncPane.close()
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
                !rail.episodesControl.contains(rail.episodesControl.mapFromItem(root, p)))
                root.showEpisodes = false
        }
    }
    ControllerRail {
        id: rail
        objectName: "rail"
        host: root
        tools: toolPopup
        readonly property bool expanded: !root.controlsIdle
        opacity: expanded ? 1 : 0
        visible: root.loaded && opacity > 0
        enabled: root.loaded && expanded
        Behavior on opacity { NumberAnimation { duration: rail.expanded ? 0 : 160 } }
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
    }
    Tools {
        id: toolPopup
        onDownloadRequested: downloads.open()
        onSyncRequested: visual => root.openSync(visual)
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
        MenuItem { text: (segments.dismissed & 1) ? qsTr("Restore intro") : qsTr("Dismiss intro"); onTriggered: segments.toggle(1) }
        MenuItem { text: (segments.dismissed & 2) ? qsTr("Restore outro") : qsTr("Dismiss outro"); onTriggered: segments.toggle(2) }
        MenuItem { text: qsTr("Subtitle timing…"); onTriggered: root.openSync(false) }
        MenuItem { text: qsTr("Visual sync…"); onTriggered: root.openSync(true) }
        MenuSeparator {}
        MenuItem { text: clips.editing ? qsTr("Close clip editor") : qsTr("Export clip…"); enabled: clips.canExport || clips.editing; onTriggered: clips.toggle() }
        MenuItem { text: qsTr("Clip between bookmarks…"); enabled: clips.canUseBookmarks; onTriggered: clips.betweenBookmarks() }
        MenuItem { text: qsTr("Mark clip start"); enabled: clips.canExport; onTriggered: clips.markStart() }
        MenuItem { text: qsTr("Mark clip end"); enabled: clips.canExport; onTriggered: clips.markEnd() }
        MenuSeparator {}
        MenuItem { text: qsTr("Find subtitles online…"); onTriggered: downloads.open() }
        MenuItem { text: qsTr("Open subtitle file…"); onTriggered: playback.chooseSubtitles() }
        MenuSeparator {}
        MenuItem { text: qsTr("Settings…"); onTriggered: settings.open() }
        MenuItem { text: qsTr("Keyboard shortcuts"); onTriggered: help.open() }
    }
    OpenSubtitlesPanel {
        id: downloads
        objectName: "onlinePanel"
        onSettingsRequested: { close(); settings.page = 5; settings.open() }
    }
    Shortcuts { id: help; accent: root.accent }
    Navigation { id: navigation; shortcutsEnabled: root.canControl; accent: root.accent }
    function openSettings() { settings.open() }
    Preferences { id: settings }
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
                color: parent.primary ? root.accent : parent.hovered ? ui.track : ui.field
                border.color: parent.visualFocus ? "white" : "transparent"
            }
            contentItem: Text {
                text: parent.text; font.pixelSize: 12; font.weight: Font.DemiBold
                color: parent.primary ? ui.accentInk : ui.text
                verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter
            }
        }
        background: Rectangle { radius: 12; color: ui.panel; border.color: ui.border }
        contentItem: Column {
            spacing: 8
            Text { text: qsTr("Load the next file?"); font.pixelSize: 17; font.bold: true; color: ui.text }
            Text {
                width: parent.width; text: playback.nextFile; elide: Text.ElideMiddle
                color: root.accent; textFormat: Text.PlainText
            }
            CheckBox {
                id: remember; text: qsTr("Remember this decision")
                palette.windowText: ui.text; palette.text: ui.text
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
                toolPopup.close()
                remember.checked = false
                next.open()
            }
        }
    }
    SettingsButton {
        objectName: "skipSegment"
        anchors { right: parent.right; bottom: rail.top; margins: 14 }
        visible: root.loaded && !root.editingMedia && segments.active !== 0 && !root.modalOpen && !toolPopup.visible && !next.visible
        height: 32; primary: true
        text: segments.active === 1 ? qsTr("Skip intro") : qsTr("Skip outro")
        onClicked: segments.skip()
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
                toolPopup.close()
                root.showEpisodes = false
                navigation.close()
                downloads.close()
                syncPane.close()
            }
            function onIndicatorRequested(symbol, text, progress) {
                feedback.show(symbol, text, progress)
            }
            function onSeekRequested(target, forward) {
                feedback.show(forward ? "skipForward" : "skipBack",
                              rail.clock(target) + " / " + rail.clock(playback.duration),
                              target / playback.duration, nav.chapterTitle(target))
            }
        }
    }
    Binding {
        target: prefs; property: "clearance"
        value: (root.fullscreen || root.compact) && !root.editingMedia && rail.visible && root.height > 0 ? (rail.height + 8) * 100 / root.height : 0
    }
    Shortcut {
        sequence: "Escape"; enabled: !toolPopup.visible && !root.modalOpen && !home.editing && !syncPane.visible && !clipDrawer.editingText
        onActivated: {
            if (next.visible) playback.respondToNext(false, remember.checked)
            else if (root.showEpisodes) root.showEpisodes = false
            else if (clips.editing) clips.toggle()
            else shell.restore()
        }
    }
    Shortcut { sequences: ["Return", "Enter"]; enabled: next.visible; onActivated: playback.respondToNext(true, remember.checked) }
    Shortcut { sequences: [StandardKey.Open]; enabled: !root.modalOpen && !next.visible; onActivated: playback.chooseFile() }
    Shortcut { sequence: "Ctrl+S"; enabled: root.canControl && !compact; onActivated: root.openSync(true) }
    Shortcut { sequence: "Ctrl+Alt+S"; enabled: root.canControl && !compact; onActivated: root.openSync(false) }
    Shortcut { sequence: "Ctrl+Alt+E"; enabled: root.canControl && !compact; onActivated: clips.toggle() }
    Shortcut { sequence: "Alt+["; enabled: root.canControl && !compact; onActivated: clips.markStart() }
    Shortcut { sequence: "Alt+]"; enabled: root.canControl && !compact; onActivated: clips.markEnd() }
    Shortcut { sequence: "Ctrl+Shift+D"; enabled: root.canControl; onActivated: downloads.open() }
    Shortcut { sequence: "Ctrl+Shift+O"; enabled: root.canControl; onActivated: playback.chooseSubtitles() }
    Shortcut { sequence: "Ctrl+Shift+H"; enabled: root.canControl; onActivated: playback.showHistory() }
    Shortcut { sequence: "Ctrl+R"; enabled: root.canControl; onActivated: playback.reveal() }
    Shortcut { sequence: "Ctrl+,"; enabled: !root.modalOpen && !next.visible; onActivated: settings.open() }
    Shortcut { sequence: "Ctrl+/"; enabled: !root.modalOpen && !next.visible; onActivated: help.open() }
    Shortcut { sequence: "Ctrl+W"; enabled: !root.modalOpen; onActivated: root.Window.window.close() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+E"; enabled: root.loaded && !root.compact && !root.modalOpen && !next.visible; onActivated: root.showEpisodes = !root.showEpisodes }
    Shortcut { objectName: "togglePlayback"; sequence: "F8"; autoRepeat: false; enabled: root.canControl; onActivated: playback.togglePause() }
    Keys.onPressed: event => {
        if (!root.canControl || toolPopup.visible) return
        const modifiers = event.modifiers & ~Qt.KeypadModifier
        if (modifiers !== Qt.NoModifier && modifiers !== Qt.ShiftModifier) return
        if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
            const seconds = modifiers === Qt.ShiftModifier ? 5 : 10
            playback.skip(event.key === Qt.Key_Left ? -seconds : seconds)
        } else if (modifiers !== Qt.NoModifier) return
        else if (event.key === Qt.Key_Space) playback.togglePause()
        else if (event.key === Qt.Key_Comma) nav.frame(-1)
        else if (event.key === Qt.Key_Period) nav.frame(1)
        else if (event.key === Qt.Key_Up) playback.volume += 5
        else if (event.key === Qt.Key_Down) playback.volume -= 5
        else return
        event.accepted = true
    }
    Shortcut { sequence: "I"; enabled: root.canControl; onActivated: segments.skip() }
    Shortcut { sequence: "M"; enabled: root.canControl; onActivated: playback.toggleMute() }
    Shortcut { sequences: ["P", "F7"]; autoRepeat: false; enabled: root.canStep; onActivated: playback.stepEpisode(-1) }
    Shortcut { sequences: ["N", "F9"]; autoRepeat: false; enabled: root.canStep; onActivated: playback.stepEpisode(1) }
    Shortcut { sequence: "A"; enabled: root.canControl; onActivated: playback.cycleTrack(true) }
    Shortcut { sequence: "S"; enabled: root.canControl; onActivated: playback.cycleTrack(false) }
    Shortcut { sequence: "["; enabled: root.canControl; onActivated: playback.setDelay(false, playback.subtitleDelay - 0.1) }
    Shortcut { sequence: "]"; enabled: root.canControl; onActivated: playback.setDelay(false, playback.subtitleDelay + 0.1) }
    Shortcut { sequence: "Shift+["; enabled: root.canControl; onActivated: playback.setDelay(true, playback.audioDelay - 0.1) }
    Shortcut { sequence: "Shift+]"; enabled: root.canControl; onActivated: playback.setDelay(true, playback.audioDelay + 0.1) }
    Shortcut { sequence: "Ctrl+Alt+P"; enabled: root.canControl && playback.hasVideo; onActivated: shell.togglePip() }
    Shortcut { sequences: ["F", "Ctrl+F", "Meta+Ctrl+F"]; enabled: root.canControl; onActivated: shell.toggleFullscreen() }
}
