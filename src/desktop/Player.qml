import QtQml
import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic
import PlayerNative 1.0

FocusScope {
    id: root
    focus: true
    Rectangle { anchors.fill: parent; color: ui.background }
    readonly property bool compact: shell.compact
    readonly property bool miniPlayer: shell.miniPlayer
    readonly property bool pip: compact && !miniPlayer
    property bool showEpisodes: false
    onShowEpisodesChanged: {
        if (showEpisodes) {
            episodes.load()
            feedback.dismiss()
            if (width < 602) side.opened = false
        }
        else if (loaded) video.forceActiveFocus()
    }
    readonly property bool loaded: playback.loaded
    readonly property string checkStatus: updater.checking ? qsTr("Checking for updates…") : ""
    Binding {
        target: root.Window.window
        property: "title"
        value: playback.title ? playback.title + (root.checkStatus ? " · " + root.checkStatus : "")
                              : Qt.application.displayName
    }
    readonly property bool hasAudio: loaded && playback.audioTracks.length > 0
    readonly property bool audioOnly: loaded && playback.audioOnly
    // An invisible search field can still accept Space and horizontal arrows. A file
    // that starts on its own, such as the next one, leaves alone a field in use.
    onLoadedChanged: if (loaded && !keysInUse) video.forceActiveFocus()
    // The menu bar on Linux and Windows sets this while one of its menus has the keys.
    property bool menuBarOpen: false
    // Pages that open on demand. Until then their item is null.
    readonly property bool episodesEditing: episodes.item?.editing ?? false
    readonly property bool syncEditing: wave.item?.editing ?? false
    readonly property bool clipTyping: clipDrawer.item?.editingText ?? false
    readonly property real episodesEdge: episodes.shown ? episodes.item.x + episodes.item.width : 0
    readonly property bool keysInUse: keysBlocked || menuBarOpen || next.visible || toolPopup.visible || episodesEditing ||
                                      syncPane.editing || syncEditing || clipTyping
    LoggingCategory { id: focusLog; name: "player.focus" }
    readonly property Item focusItem: Window.activeFocusItem
    // The window's root item loses focus when another window takes the keyboard.
    readonly property bool windowFocused: Window.contentItem !== null && Window.contentItem.activeFocus
    onFocusItemChanged: Qt.callLater(keepFocus)
    onWindowFocusedChanged: Qt.callLater(keepFocus)
    // A popup fading out still counts as in use, and may leave focus behind it.
    onKeysInUseChanged: Qt.callLater(keepFocus)
    // Space and the arrows reach the player only through its own items. When focus
    // lands anywhere else, such as on the window itself or on a hidden item, only
    // the window's shortcuts still work, so give the keys back to the video.
    function keepFocus() {
        if (!windowFocused || !loaded || keysInUse) return
        const item = Window.activeFocusItem
        // Closed panels and screens are disabled. One still sliding in is invisible
        // for a moment but already enabled, so its focus stays.
        if (item && (item.visible || item.enabled)) {
            for (let parent = item; parent; parent = parent.parent)
                if (parent === root) return
        }
        console.info(focusLog, "Returning the keys to the video from", item)
        video.forceActiveFocus()
    }
    // The Settings window takes the keys while it has focus. Otherwise the player's shortcuts would fire there too.
    readonly property bool keysBlocked: modalOpen || (settings.item?.focused ?? false) || (equalizerDialog.item?.focused ?? false)
    readonly property bool modalOpen: home.modalOpen || downloads.shown || creationPanel.shown || queuePanel.shown || leaving.visible || navigation.visible || settingsOpen ||
                                      (equalizerDialog.item?.embedded ?? false) || actions.shown || help.shown || whatsNew.shown
    // Full-size panels need the regular window. The track prompt fits either size.
    onModalOpenChanged: if (modalOpen && miniPlayer) shell.restore()
    readonly property bool canControl: loaded && !episodesEditing && !syncPane.editing && !syncEditing && !clipTyping && !keysBlocked && !next.visible
    readonly property bool canCreateSubtitles: canControl && playback.hasVideo
    readonly property bool canStep: canControl || next.visible
    readonly property color accent: ui.accent
    readonly property bool fullscreen: !compact && shell.fullscreen
    readonly property bool autoHide: loaded && (fullscreen || pip) && !rail.dragging &&
                                     !editingMedia && !showEpisodes && !toolPopup.visible && !modalOpen && !next.visible
    property bool controlsIdle: false
    property bool pipPointerOutside: false
    function updateControls() {
        controlsIdle = autoHide && pip && pipPointerOutside
        if (autoHide && !controlsIdle) idle.restart()
        else idle.stop()
    }
    onAutoHideChanged: updateControls()
    Connections {
        target: shell
        enabled: root.pip || root.autoHide
        function onPointerActivity(inside) {
            if (!inside && !root.pip) return
            root.pipPointerOutside = !inside
            root.updateControls()
        }
    }
    onMiniPlayerChanged: if (miniPlayer) feedback.dismiss()
    onCompactChanged: {
        pipPointerOutside = false
        showEpisodes = false
        toolPopup.close()
        if (compact) {
            root.closeSync()
            if (clips.editing) clips.toggle()
        }
    }
    Timer { id: idle; interval: 3000; onTriggered: root.controlsIdle = true }
    // The pointer hides when it rests over the picture: with the controls in full
    // screen, and after the same delay in a window, where the controls stay.
    property bool pointerResting: false
    property bool pointerOverPicture: false
    readonly property bool pointerHidden: pointerOverPicture && loaded && playback.hasVideo && !compact &&
                                          !keysBlocked && !next.visible && !actions.shown && !toolPopup.visible &&
                                          !rail.dragging && (fullscreen ? !rail.expanded : pointerResting)
    function updatePointer(inside) {
        const p = pictureHover.point.position
        // Anything above the picture, such as the controls or a side panel, keeps the pointer.
        pointerOverPicture = inside && pictureHover.hovered &&
                             root.childAt(viewport.x + p.x, viewport.y + p.y) === viewport
    }
    // Shell reports the move before the scene delivers it, so the picture's hover
    // handler updates where the pointer is, and this only restarts the delay.
    function pointerMoved(inside) {
        pointerResting = false
        if (inside) pointerRest.restart()
        else {
            pointerRest.stop()
            pointerOverPicture = false
        }
    }
    Timer {
        id: pointerRest; interval: 3000
        onTriggered: {
            root.updatePointer(true)
            root.pointerResting = root.pointerOverPicture
        }
    }
    // The controls slide away under a still pointer, which then rests over the picture.
    onControlsIdleChanged: if (controlsIdle) updatePointer(pictureHover.hovered)
    Connections {
        target: shell
        function onPointerActivity(inside) { root.pointerMoved(inside) }
    }
    Binding { target: shell; property: "pointerHidden"; value: root.pointerHidden }
    Binding { target: playback; property: "keyContinues"; value: prefs.keyContinues }
    Binding { target: playback; property: "continuation"; value: prefs.keyContinues ? home.lastVideo : "" }
    Binding { target: historyModel; property: "followed"; value: prefs.keyContinues && home.lastGroup ? home.lastGroup.path : "" }
    DropArea {
        id: dropTarget
        anchors.fill: parent
        readonly property bool playable: containsDrag && playback.draggedOpens
        onEntered: drag => playback.lookAtDragged(drag.hasUrls ? drag.urls : [])
        onDropped: drop => {
            if (drop.hasUrls && drop.urls.length === 1)
                playback.openDroppedFile(drop.urls[0])
        }
    }
    Rectangle {
        anchors.fill: parent; anchors.margins: 6; z: 10; radius: 10
        visible: dropTarget.containsDrag && !home.empty; color: "#222b6573"; border.color: root.accent; border.width: 2
    }

    component PanelMotion: QtObject {
        property bool opened: false
        property real progress: opened ? 1 : 0
        readonly property bool moving: progress > 0 && progress < 1
        Behavior on progress { NumberAnimation { duration: 200; easing.type: Easing.InOutCubic } }
    }
    // Keep the transcript available for a future revision. Visual sync is the only editor for now.
    readonly property bool transcriptEnabled: false
    PanelMotion { id: side }
    PanelMotion { id: syncMotion }
    PanelMotion { id: clipMotion; opened: clips.editing }
    PanelMotion { id: episodeMotion; opened: root.showEpisodes && !root.compact }
    // The floating rail slides over the video, never resizing its framebuffer.
    PanelMotion { id: controlMotion; opened: !root.controlsIdle }
    readonly property bool movingPanels: side.moving || episodeMotion.moving || syncMotion.moving || clipMotion.moving || railHeight.running
    readonly property bool syncOpen: side.opened || syncMotion.opened
    readonly property bool editingMedia: syncOpen || clips.editing
    readonly property real drawerInset: Math.max((wave.item?.height ?? 0) * syncMotion.progress, (clipDrawer.item?.height ?? 0) * clipMotion.progress)
    readonly property real editProgress: Math.max(side.progress, syncMotion.progress, clipMotion.progress)
    // mpv sizes text by the height of the window, black bars included. A panel can cover those bars or make the picture
    // narrower, so text goes by the picture from when one starts to move until all are gone. Then this is what the bars
    // add without panels, so the size is the same at both ends and mpv never has to change it together with the picture.
    Binding {
        target: playback; property: "textScale"
        value: {
            if (Math.max(root.editProgress, episodeMotion.progress) === 0) return 0
            const height = root.height - (rail.floating || root.miniPlayer ? 0 : rail.heightAt(root.width))
            return Math.max(1, height * playback.videoAspect / Math.max(1, root.width))
        }
    }
    onSyncOpenChanged: subtitleSync.setActive(syncOpen)
    function closeSync() {
        side.opened = false
        syncMotion.opened = false
    }
    function toggleAudioSync() {
        if (loaded && !compact && playback.hasVideo) openSync(true, true)
    }
    function openSync(visual, audio = false) {
        if (!visual && !transcriptEnabled) return
        if (root.compact) shell.restore()
        if (clips.editing) clips.toggle()
        feedback.dismiss()
        if (visual) {
            const drawer = wave.load()
            if (syncMotion.opened && drawer.audioSelected === audio) {
                syncMotion.opened = false
            } else {
                syncMotion.opened = true
                drawer.selectTrack(audio)
                return
            }
        } else {
            if (!side.opened && width < 602) root.showEpisodes = false
            side.opened = !side.opened
        }
        if (loaded) video.forceActiveFocus()
    }
    Rectangle {
        id: viewport
        objectName: "videoViewport"
        clip: true; color: "black"
        x: rail.x; width: rail.width
        HoverHandler {
            id: pictureHover
            onPointChanged: root.updatePointer(true)
            onHoveredChanged: root.updatePointer(hovered)
        }
        height: root.miniPlayer ? root.height : Math.max(1, root.height - root.drawerInset -
                         rail.height * (root.fullscreen || root.pip ? root.editProgress : 1))
        VideoSurface {
            id: video; objectName: "video"; player: playback
            anchors.centerIn: parent
            // Resize the mpv framebuffer once at rest. During motion, fit its
            // letterboxed picture to the animated viewport without stretching.
            property size backing: Qt.size(1, 1)
            Binding on backing {
                when: !root.movingPanels
                value: Qt.size(viewport.width, viewport.height)
                restoreMode: Binding.RestoreNone
            }
            width: Math.max(1, backing.width); height: Math.max(1, backing.height)
            readonly property real aspect: playback.videoAspect > 0 ? playback.videoAspect : width / height
            scale: Math.min(viewport.width / aspect, viewport.height) / Math.min(width / aspect, height)
        }
        Loader {
            anchors.fill: parent
            active: root.miniPlayer || root.audioOnly
            sourceComponent: AudioPresentation {
                miniPlayer: root.miniPlayer
                bottomInset: root.fullscreen ? rail.height * (1 - root.editProgress) : 0
            }
        }
        TapHandler {
            enabled: root.loaded && !root.compact
            onDoubleTapped: shell.toggleFullscreen()
        }
        // A press on the picture gives the keys back to the player. It takes no grab,
        // so the double click and the click that closes the episode panel still work.
        PointHandler {
            enabled: root.loaded && !root.compact
            acceptedButtons: Qt.LeftButton
            onActiveChanged: if (active) video.forceActiveFocus()
        }
        // In the mini player this covers the whole window, as the picture does elsewhere.
        PictureWheel {
            objectName: "pictureWheel"
            anchors.fill: parent
            enabled: root.loaded && !root.keysBlocked && !next.visible
        }
        // Picture in picture keeps the menu. The mini player has no picture to click.
        TapHandler {
            enabled: root.loaded && !root.miniPlayer
            acceptedButtons: Qt.RightButton
            onTapped: point => actions.load().popup(root, viewport.mapToItem(root, point.position))
        }
    }
    Loader {
        id: syncPane
        active: root.transcriptEnabled
        objectName: active ? "syncPane" : ""
        readonly property bool editing: item !== null && item.editing
        enabled: side.opened; visible: opacity > 0; opacity: side.progress
        width: Math.min(321, parent.width); height: parent.height - root.drawerInset
        x: parent.width - width * side.progress
        z: 3
        sourceComponent: SubtitleSyncPanel {
            visual: syncMotion.opened
            onToggleVisual: root.openSync(true)
            onCloseRequested: root.openSync(false)
            onLineRequested: time => wave.load().showLine(time)
        }
    }
    OnDemand {
        id: wave
        SyncDrawer {
            objectName: "visualSync"
            enabled: syncMotion.opened; visible: opacity > 0; opacity: syncMotion.progress
            width: parent.width
            height: Math.min(291, Math.max(165, parent.height * .48), Math.max(96, parent.height - rail.height - 24))
            y: parent.height - height * syncMotion.progress
            z: 4
            onCloseRequested: syncMotion.opened = false
        }
    }
    OnDemand {
        id: clipDrawer
        ClipDrawer {
            objectName: "clipDrawer"
            enabled: clips.editing; visible: opacity > 0; opacity: clipMotion.progress
            width: parent.width
            y: parent.height - height * clipMotion.progress
            z: 6
            availableHeight: parent.height - rail.height
        }
    }
    Connections {
        target: clips
        function onChanged() {
            if (!clips.editing) return
            root.closeSync()
            clipDrawer.load()
        }
    }
    onEditingMediaChanged: if (!editingMedia && loaded) video.forceActiveFocus()
    History {
        id: home
        checkStatus: root.checkStatus
        anchors.fill: parent
        visible: !root.loaded && playback.title.length === 0
        enabled: visible
        canAnnounce: root.Window.active && !root.keysBlocked && !playback.error.length
        accent: root.accent
        dragging: dropTarget.playable
        opening: openingCard.message
        onPlayFile: path => playback.open(path)
        onSettingsRequested: settings.open()
        onUpdatesRequested: root.openAbout()
        onQueueRequested: root.openQueue()
        onCreateRequested: files => root.createFor(files)
    }
    Rectangle {
        id: errorBanner
        objectName: "errorBanner"
        // The reason there is no sound waits for other problems to be read.
        readonly property bool outputNotice: !playback.error.length && playback.outputNotice.length > 0
        readonly property string notice: outputNotice ? playback.outputNotice : playback.error
        visible: notice.length > 0
        z: 5
        anchors { top: parent.top; topMargin: 12; horizontalCenter: parent.horizontalCenter }
        width: Math.min(480, parent.width - 24)
        height: Math.max(48, message.implicitHeight + 24)
        radius: 10
        // Tint the theme's own surface so the banner reads as an error in light and dark themes.
        readonly property color tone: ui.dark ? "#ff827a" : "#b42321"
        color: Qt.tint(ui.background, Qt.alpha(tone, ui.dark ? .16 : .09))
        border.color: Qt.alpha(tone, ui.dark ? .42 : .34)
        Accessible.role: Accessible.AlertMessage
        Accessible.name: notice
        Glyph {
            id: alertGlyph
            symbol: "alert"; ink: errorBanner.tone
            width: 18; height: 18
            anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }
        }
        Text {
            id: message
            anchors { left: alertGlyph.right; leftMargin: 10; right: dismiss.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
            textFormat: Text.PlainText; wrapMode: Text.Wrap
            text: errorBanner.notice; color: ui.text; font.pixelSize: 13; lineHeight: 1.15
        }
        IconButton {
            id: dismiss
            objectName: "dismissError"
            symbol: "close"; label: errorBanner.outputNotice ? qsTr("Dismiss") : qsTr("Dismiss error")
            width: 28; height: 28
            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            onClicked: errorBanner.outputNotice ? playback.dismissOutputNotice() : playback.dismissError()
        }
    }
    OnDemand {
        id: episodes
        Episodes {
            objectName: "leftPanel"
            enabled: episodeMotion.opened; visible: opacity > 0; opacity: episodeMotion.progress
            width: Math.min(281, parent.width); height: parent.height - root.drawerInset
            x: width * (episodeMotion.progress - 1)
            z: 4
            onCloseRequested: root.showEpisodes = false
            onCreateRequested: files => root.createFor(files)
            accent: root.accent
        }
    }
    TapHandler {
        enabled: root.showEpisodes
        onTapped: event => {
            const p = event.position
            const panel = episodes.item
            if (!panel.contains(panel.mapFromItem(root, p)) &&
                !rail.episodesControl.contains(rail.episodesControl.mapFromItem(root, p)))
                root.showEpisodes = false
        }
    }
    ControllerRail {
        id: rail
        objectName: "rail"
        host: root
        tools: toolPopup
        readonly property bool floating: root.fullscreen || root.pip
        readonly property bool expanded: !floating || controlMotion.opened
        readonly property real reveal: floating ? controlMotion.progress : 1
        opacity: reveal
        visible: root.loaded && !root.miniPlayer && reveal > 0
        enabled: root.loaded && !root.miniPlayer && expanded
        // Dock each sidebar when the controller still has room. On narrow
        // windows the left panel slides over the video like the right one.
        readonly property real rightInset: parent.width >= 620 ? syncPane.width * side.progress : 0
        x: Math.min((episodes.item?.width ?? 0) * episodeMotion.progress, Math.max(0, parent.width - rightInset - 320))
        width: parent.width - x - rightInset
        y: parent.height - root.drawerInset - height * reveal
        Behavior on height {
            enabled: side.moving || episodeMotion.moving
            NumberAnimation { id: railHeight; duration: 100; easing.type: Easing.InOutCubic }
        }
    }
    Tools {
        id: toolPopup
        transcriptEnabled: root.transcriptEnabled
        onDownloadRequested: downloads.open()
        onCreationRequested: root.openCreation()
        onCreationSaveRequested: creationPanel.load().show(true)
        onSyncRequested: visual => root.openSync(visual)
        onAudioSyncRequested: root.toggleAudioSync()
        objectName: "tools"
        accent: root.accent
        x: Math.max(0, rail.x + rail.width - width - 10)
        y: Math.max(10, rail.y - height - 4)
    }
    PipHandles {
        anchors.fill: parent
        visible: root.pip
        videoHeight: rail.y
    }
    KeyNames { id: keyNames }
    OnDemand {
        id: actions
        PlaybackMenu { objectName: "playbackMenu"; host: root; names: keyNames }
    }
    OnDemand {
        id: downloads
        OnlineSubtitlesPanel {
            objectName: "onlinePanel"
            onSettingsRequested: { close(); root.showSettings(5) }
        }
    }
    OnDemand {
        id: help
        Shortcuts { names: keyNames; accent: root.accent; transcriptEnabled: root.transcriptEnabled }
    }
    OnDemand {
        id: whatsNew
        // The largest page, and one that always opens at the top.
        keep: false
        WhatsNew { objectName: "whatsNew"; releases: releaseNotes }
    }
    Navigation { id: navigation; shortcutsEnabled: root.canControl; accent: root.accent }
    readonly property bool settingsOpen: settings.item?.embedded ?? false
    // The page on screen, or -1 while Settings is closed.
    readonly property int settingsPage: settings.shown ? settings.item.page : -1
    function openSettings() { settings.open() }
    function showSettings(page) {
        settings.load().page = page
        settings.open()
    }
    function closeSettings() { settings.close() }
    function openAbout() { showSettings(7) }
    function checkUpdates() {
        openAbout()
        updater.check()
    }
    function openDownloads() { downloads.open() }
    function openCreation() { creationPanel.load().show(false) }
    function createForFiles() {
        const files = shell.chooseVideos()
        if (files.length) createFor(files)
    }
    function createFor(files) {
        subtitleBatch.open(files)
        creationPanel.load().showBatch()
    }
    function openQueue() { queuePanel.open() }
    OnDemand { id: queuePanel; SubtitleJobs { objectName: "queuePanel" } }
    OnDemand {
        id: creationPanel
        CreateSubtitles {
            objectName: "createPanel"
            onSettingsRequested: settings.load().openModels()
        }
    }
    function openEqualizer() { equalizerDialog.open() }
    function openShortcuts() { help.open() }
    function openWhatsNew() { whatsNew.open() }
    function jumpToTime() { navigation.show() }
    function toggleVisualSync() { openSync(true) }
    function toggleClipEditor() { clips.toggle() }
    function quickClip(range, mode) { clips.quickExport(range, mode, prefs.clipFolder) }
    function saveScreenshot() { playback.saveScreenshot(prefs.screenshotFolder) }
    function toggleCompact() { shell.toggleCompact() }
    function toggleFullscreen() { shell.toggleFullscreen() }
    readonly property bool canOpenMenu: !modalOpen && !next.visible && !toolPopup.visible
    readonly property bool canEditClip: canControl && !compact && (clips.canExport || clips.editing)
    readonly property bool canSaveScreenshot: canControl && playback.hasVideo
    readonly property bool clipEditing: clips.editing
    readonly property bool canQuickClip: canControl && !compact && clips.canExport && !clips.running
    readonly property bool canClipBookmarks: canQuickClip && clips.canUseBookmarks
    readonly property var clipFormats: clips.formats
    readonly property bool visualSyncOpen: syncMotion.opened && !wave.item.audioSelected
    readonly property bool audioSyncOpen: syncMotion.opened && wave.item.audioSelected
    AudioPalette {
        id: audioPalette
        objectName: "audioPalette"
        source: prefs.audioColors
        background: ui.background; accent: ui.accent
        Binding on cover {
            // Keep the last cover's colors while the next track loads.
            when: playback.loaded
            value: playback.audioCover.length > 0 ? playback.path : ""
            restoreMode: Binding.RestoreNone
        }
    }
    OnDemand { id: settings; Preferences {} }
    OnDemand {
        id: equalizerDialog
        EqualizerDialog {
            // It opens from a menu that has closed by now, so the keys would have nowhere to go.
            onEmbeddedChanged: if (!embedded && root.loaded) video.forceActiveFocus()
        }
    }
    PanelPopup {
        id: next
        objectName: "nextPrompt"
        anchors.centerIn: parent
        readonly property bool tight: root.height < 270 || root.width < 400
        // Loading the next file clears both while the prompt fades out, so it keeps what it opened with.
        property bool video: true
        property string file
        width: Math.min(root.width - 16, 400)
        padding: root.miniPlayer ? 10 : tight ? 12 : 24
        modal: true; focus: true
        closePolicy: Popup.NoAutoClose
        background: Rectangle { radius: 15; color: ui.surface(.055); border.color: ui.border }
        contentItem: Column {
            spacing: next.tight ? 8 : 16
            // Handle completion keys here because the modal blocks window shortcuts.
            focus: true
            Keys.onPressed: event => {
                if (event.modifiers !== Qt.NoModifier && event.modifiers !== Qt.KeypadModifier) return
                const load = event.key === Qt.Key_Return || event.key === Qt.Key_Enter
                if (load || event.key === Qt.Key_Escape) {
                    event.accepted = true
                    if (!event.isAutoRepeat) playback.respondToNext(load, remember.checked)
                    return
                }
                const previous = event.key === Qt.Key_P || event.key === Qt.Key_F7
                const forward = event.key === Qt.Key_N || event.key === Qt.Key_F9
                if (!previous && !forward) return
                event.accepted = true
                if (!event.isAutoRepeat) playback.stepEpisode(previous ? -1 : 1)
            }
            Text {
                visible: !root.miniPlayer
                text: next.video ? qsTr("Load the next video?") : qsTr("Load the next track?")
                font.pixelSize: 13; font.bold: true; color: ui.text
            }
            Text {
                objectName: "nextMessage"
                width: parent.width
                text: root.miniPlayer ? qsTr("Load and play %1?").arg(next.file)
                                      : qsTr("Playback has finished. Load and play %1?").arg(next.file)
                color: ui.text; textFormat: Text.PlainText; font.pixelSize: 13
                wrapMode: Text.Wrap; maximumLineCount: root.miniPlayer ? 1 : next.tight ? 2 : 4; elide: Text.ElideRight
            }
            SettingsCheck {
                id: remember; objectName: "rememberNextFile"
                text: next.video ? qsTr("Remember for videos") : qsTr("Remember for audio")
            }
            Text {
                width: parent.width; visible: root.height >= 210
                text: next.video
                    ? qsTr("Change this in Settings → Playback → Video → When a video finishes.")
                    : qsTr("Change this in Settings → Playback → Audio → When a track finishes.")
                color: ui.muted; font.pixelSize: 13; wrapMode: Text.Wrap
            }
            Row {
                id: nextChoices
                spacing: 8
                anchors.right: parent.right
                // The prompt closes on a click, and a button that kept focus would keep the keys.
                SettingsButton { text: qsTr("Back to history"); focusPolicy: Qt.TabFocus; onClicked: playback.respondToNext(false, remember.checked) }
                SettingsButton { text: qsTr("Load next"); primary: true; focusPolicy: Qt.TabFocus; onClicked: playback.respondToNext(true, remember.checked) }
            }
        }
        Connections {
            target: playback
            function onCompletionChanged() {
                if (!playback.nextFile) { next.close(); return }
                toolPopup.close()
                remember.checked = false
                next.video = playback.hasVideo
                next.file = playback.nextFile
                next.open()
            }
        }
    }
    LeaveQuestion {
        id: leaving
        tight: next.tight
        onAboutToShow: toolPopup.close()
    }
    // Both questions are modal, and a modal popup blocks every item beneath it, the
    // PiP handles included. Above them in the popup layer, this copy keeps
    // the window movable and resizable. A small PiP is mostly question, so the
    // card moves the window too. Only its controls take presses, and the
    // question keeps the keys.
    PipHandles {
        objectName: "promptPipHandles"
        parent: root.pip && (next.visible || leaving.visible) ? root.Overlay.overlay : null
        z: leaving.z + 1
        width: root.width; height: root.height
        name: "promptPip"
        videoHeight: rail.y
        takesFocus: false
        exclude: [remember, nextChoices, leaving.answers, leaving.closer]
    }
    Button {
        id: skipSegment
        objectName: "skipSegment"
        // A mouse press would otherwise keep the keys here after the button hides.
        focusPolicy: Qt.TabFocus
        // Reached with Tab, it hands the keys back once its segment is over, even
        // when that happens while another window has the keyboard.
        onVisibleChanged: if (!visible) focus = false
        anchors { right: parent.right; bottom: rail.top; margins: root.compact ? 12 : 24 }
        visible: root.loaded && !root.miniPlayer && !root.editingMedia && segments.active !== 0 && !root.modalOpen && !toolPopup.visible && !next.visible
        height: 32; horizontalPadding: 12; verticalPadding: 0
        text: segments.active === 1 ? qsTr("Skip Intro") : segments.active === 4 ? qsTr("Skip Break") : qsTr("Skip Outro")
        ToolTip.visible: hovered; ToolTip.delay: 500; ToolTip.text: text + " (I)"
        background: Rectangle {
            radius: 8; color: skipSegment.down ? "#eb000000" : "#cc000000"
            border.color: skipSegment.visualFocus ? "white" : skipSegment.hovered ? "#80ffffff" : "#40ffffff"
        }
        contentItem: Row {
            spacing: 7
            Glyph {
                anchors.verticalCenter: parent.verticalCenter
                width: 18; height: 18; symbol: "next"; ink: "white"
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: skipSegment.text; color: "white"; font.pixelSize: 12; font.weight: Font.DemiBold
            }
        }
        onClicked: segments.skip()
    }
    // A timing fix found in the background, offered the way Skip Intro is.
    Row {
        id: subtitleFix
        objectName: "subtitleFix"
        anchors { right: skipSegment.visible ? skipSegment.left : parent.right; bottom: rail.top
                  rightMargin: skipSegment.visible ? 8 : root.compact ? 12 : 24; bottomMargin: root.compact ? 12 : 24 }
        visible: root.loaded && !root.miniPlayer && !root.editingMedia && (subtitleSync.fixState !== 0 || secondSubtitles.fixState !== 0) && !root.modalOpen && !toolPopup.visible && !next.visible
        spacing: 4
        OverlayPill {
            objectName: "fixSubtitles"
            visible: subtitleSync.fixState !== 0
            symbol: subtitleSync.fixState === 2 ? "undo" : "cc"
            text: subtitleSync.fixState === 2 ? qsTr("Undo Fix") : qsTr("Fix Subtitles")
            ToolTip.visible: hovered; ToolTip.delay: 500
            ToolTip.text: subtitleSync.fixState === 2 ? qsTr("Restore the original subtitle timing") : subtitleSync.fixSummary
            Accessible.description: subtitleSync.fixSummary
            onClicked: subtitleSync.fixState === 2 ? subtitleSync.undoFix() : subtitleSync.applyFix()
        }
        OverlayPill {
            objectName: "dismissSubtitleFix"
            visible: subtitleSync.fixState === 1
            symbol: "close"; Accessible.name: qsTr("Don't fix subtitles for this video")
            ToolTip.visible: hovered; ToolTip.delay: 500; ToolTip.text: Accessible.name
            onClicked: subtitleSync.dismissFix()
        }
        // The second subtitle's own fix, which leaves the main track's timing alone.
        OverlayPill {
            objectName: "fixSecondSubtitles"
            visible: secondSubtitles.fixState !== 0
            symbol: secondSubtitles.fixState === 2 ? "undo" : "cc"
            text: secondSubtitles.fixState === 2 ? qsTr("Undo Fix") : qsTr("Fix Top Subtitles")
            ToolTip.visible: hovered; ToolTip.delay: 500
            ToolTip.text: secondSubtitles.fixState === 2 ? qsTr("Restore the original timing of the top subtitles") : secondSubtitles.fixSummary
            Accessible.description: secondSubtitles.fixSummary
            onClicked: secondSubtitles.fixState === 2 ? secondSubtitles.undoFix() : secondSubtitles.applyFix()
        }
        OverlayPill {
            objectName: "dismissSecondSubtitleFix"
            visible: secondSubtitles.fixState === 1
            symbol: "close"; Accessible.name: qsTr("Don't fix the top subtitles for this video")
            ToolTip.visible: hovered; ToolTip.delay: 500; ToolTip.text: Accessible.name
            onClicked: secondSubtitles.dismissFix()
        }
    }
    // Keep the timer actions above other controls along the bottom of the picture.
    SleepWarning {
        id: sleepWarning
        objectName: "sleepWarning"
        readonly property real margin: root.compact ? 12 : 24
        readonly property Item below: skipSegment.visible ? skipSegment : subtitleFix.visible ? subtitleFix : clipStatus.visible ? clipStatus : null
        availableWidth: root.width - 2 * margin
        anchors { right: parent.right; rightMargin: margin; bottom: below ? below.top : rail.top; bottomMargin: below ? 8 : margin }
        visible: root.loaded && !root.miniPlayer && sleepTimer.warning && !root.modalOpen && !toolPopup.visible && !next.visible
    }
    // The way back from a line that was looked up in another place. It hides with the pointer, unless more lines are
    // being tried.
    Row {
        id: lookBack
        objectName: "lookBack"
        readonly property var from: playback.lookedFrom
        readonly property bool offered: !!from.file || !!from.history
        property bool resting: false
        readonly property bool wanted: offered && root.loaded && !root.miniPlayer && !root.editingMedia && !root.modalOpen && !toolPopup.visible &&
                                       (root.showEpisodes || playback.paused || shell.screenReader || (!resting && rail.expanded) || backToPlace.hovered || stayHere.hovered)
        // Where the notes above it begin.
        readonly property var floor: visible ? top : rail.top
        readonly property real gap: visible ? 8 : root.compact ? 12 : 24
        function wake() { resting = false; backRest.restart() }
        onFromChanged: wake()
        anchors { left: parent.left; bottom: rail.top
                  leftMargin: root.episodesEdge + (root.compact ? 12 : 24)
                  bottomMargin: root.compact ? 12 : 24 }
        opacity: wanted ? 1 : 0
        visible: opacity > 0
        enabled: wanted
        Behavior on opacity { NumberAnimation { duration: 150 } }
        spacing: 4
        Timer { id: backRest; interval: 6000; onTriggered: lookBack.resting = true }
        Connections {
            target: shell
            enabled: lookBack.offered
            function onPointerActivity(inside) { if (inside) lookBack.wake() }
        }
        OverlayPill {
            id: backToPlace
            objectName: "backToPlace"
            symbol: "undo"
            // The text stays while it fades out.
            property string label
            readonly property string wantedLabel: {
                if (!lookBack.offered) return label
                if (lookBack.from.history) return qsTr("Back to History")
                const time = rail.clock(lookBack.from.position)
                if (lookBack.from.here) return qsTr("Back to %1").arg(time)
                const episode = lineSearch.code(lookBack.from.file)
                return qsTr("Back to %1 · %2").arg(episode.length > 28 ? episode.slice(0, 27) + "…" : episode).arg(time)
            }
            onWantedLabelChanged: label = wantedLabel
            text: label
            onClicked: playback.goBack()
        }
        OverlayPill {
            id: stayHere
            objectName: "stayHere"
            symbol: "close"; Accessible.name: qsTr("Keep watching here")
            ToolTip.visible: hovered; ToolTip.delay: 500; ToolTip.text: Accessible.name
            onClicked: playback.stay()
        }
    }
    Row {
        id: generationStatus
        objectName: "generationStatus"
        property bool dismissed: true
        readonly property bool running: creation.busy
        anchors { left: parent.left; bottom: clipStatus.visible ? clipStatus.top : lookBack.floor
                  leftMargin: root.episodesEdge + (root.compact ? 12 : 24)
                  bottomMargin: clipStatus.visible ? 8 : lookBack.gap }
        visible: root.loaded && !root.miniPlayer && !root.modalOpen && !toolPopup.visible && !next.visible && (running || !dismissed)
        spacing: 4
        Connections {
            target: playback
            function onMediaChanging() { generationStatus.dismissed = true }
        }
        // Stays after a job to say how it went, unless it was cancelled.
        onRunningChanged: dismissed = !running && !creation.error
        Connections {
            target: creation
            function onCreated() { generationStatus.dismissed = false }
        }
        OverlayPill {
            objectName: "generationDetails"
            symbol: creation.error ? "alert" : "cc"
            text: generationStatus.running ? [qsTr("Subtitles"), creation.stage, creation.progress < 0 ? "" : Math.floor(creation.progress * 100) + "%"].filter(Boolean).join(" · ")
                : creation.needsLanguage ? qsTr("Choose the language") : creation.error ? qsTr("Subtitle error") : qsTr("Subtitles ready")
            ToolTip.visible: hovered && !!ToolTip.text; ToolTip.delay: 400
            ToolTip.text: creation.error || [creation.status, creation.timeLeft].filter(Boolean).join("\n") || subtitleTranslation.resultTitle || transcription.resultTitle
            Accessible.description: ToolTip.text
            onClicked: creationPanel.load().show(!creation.error)
        }
        OverlayPill {
            objectName: "generationDismiss"
            symbol: "close"
            Accessible.name: generationStatus.running ? qsTr("Cancel creating subtitles") : qsTr("Dismiss")
            ToolTip.visible: hovered; ToolTip.delay: 400; ToolTip.text: Accessible.name
            onClicked: {
                creation.cancel()
                generationStatus.dismissed = true
            }
        }
        Timer {
            running: generationStatus.visible && !generationStatus.running && !creation.error
            interval: 8000
            onTriggered: generationStatus.dismissed = true
        }
    }
    // The videos in the subtitle queue. It can take hours, so while it runs this hides with the
    // pointer. At the end it stays until someone has seen how it went.
    Row {
        id: queueStatus
        objectName: "queueStatus"
        readonly property bool running: subtitleQueue.active
        readonly property bool waiting: !!subtitleQueue.paused
        property bool resting: false
        readonly property bool wanted: root.loaded && !root.miniPlayer && !root.modalOpen && !toolPopup.visible && !next.visible &&
                                       subtitleQueue.videos.length > 0 && (!running || waiting || shell.screenReader || (!resting && rail.expanded) || queueDetails.hovered)
        function wake() { resting = false; queueRest.restart() }
        onRunningChanged: wake()
        onWaitingChanged: wake()
        anchors { left: parent.left; leftMargin: generationStatus.anchors.leftMargin
                  bottom: generationStatus.visible ? generationStatus.top : clipStatus.visible ? clipStatus.top : lookBack.floor
                  bottomMargin: generationStatus.visible || clipStatus.visible ? 8 : lookBack.gap }
        opacity: wanted ? 1 : 0
        visible: opacity > 0
        enabled: wanted
        Behavior on opacity { NumberAnimation { duration: 150 } }
        spacing: 4
        Timer { id: queueRest; interval: 4000; onTriggered: queueStatus.resting = true }
        Connections {
            target: shell
            enabled: queueStatus.running
            function onPointerActivity(inside) { if (inside) queueStatus.wake() }
        }
        OverlayPill {
            id: queueDetails
            objectName: "queueDetails"
            symbol: queueStatus.waiting || subtitleQueue.failed ? "alert" : "cc"
            text: (queueStatus.waiting ? qsTr("Subtitles paused · %1") : qsTr("Subtitles · %1")).arg(subtitleQueue.summary)
            ToolTip.visible: hovered && !!ToolTip.text; ToolTip.delay: 400
            ToolTip.text: subtitleQueue.paused || subtitleQueue.timeLeft || subtitleQueue.outcome
            Accessible.description: ToolTip.text
            onClicked: root.openQueue()
        }
        OverlayPill {
            objectName: "queueDismiss"
            visible: !queueStatus.running
            symbol: "close"
            Accessible.name: qsTr("Dismiss")
            ToolTip.visible: hovered; ToolTip.delay: 400; ToolTip.text: Accessible.name
            onClicked: subtitleQueue.clear()
        }
    }
    // Clips exported from the menu, or left exporting when the clip panel closes, report here.
    Row {
        id: clipStatus
        objectName: "clipStatus"
        property bool cancelled: false
        anchors { left: parent.left; bottom: lookBack.floor
                  leftMargin: root.episodesEdge + (root.compact ? 12 : 24)
                  bottomMargin: lookBack.gap }
        visible: root.loaded && !root.miniPlayer && !clips.editing && !root.modalOpen && (clips.running || !!clips.output || !!clips.error)
        spacing: 4
        OverlayPill {
            id: clipResult
            objectName: "clipStatusMain"
            symbol: clips.running ? "scissors" : clips.output ? "folder" : "alert"
            text: clips.running ? qsTr("Exporting clip · %1%").arg(Math.floor(clips.progress * 100))
                : clips.output ? qsTr("Clip saved · Show") : clipStatus.cancelled ? qsTr("Export cancelled") : qsTr("Clip not exported")
            ToolTip.visible: hovered && !!ToolTip.text; ToolTip.delay: 500
            ToolTip.text: clips.output || clips.error
            Accessible.description: ToolTip.text
            onClicked: if (clips.output) { clips.reveal(); clips.dismiss() }
        }
        OverlayPill {
            objectName: "clipStatusClose"
            symbol: "close"; Accessible.name: clips.running ? qsTr("Cancel export") : qsTr("Dismiss")
            ToolTip.visible: hovered; ToolTip.delay: 500; ToolTip.text: Accessible.name
            onClicked: {
                if (!clips.running) return clips.dismiss()
                clipStatus.cancelled = true
                clips.cancel()
            }
        }
        // Saved clips and cancellations clear themselves. Other errors wait to be read.
        Timer {
            interval: 8000
            running: clipStatus.visible && !clips.running && (!!clips.output || clipStatus.cancelled) && !clipResult.hovered
            onTriggered: clips.dismiss()
        }
        Connections {
            target: clips
            function onChanged() { if (!clips.output && !clips.error && !clips.running) clipStatus.cancelled = false }
        }
    }
    FeedbackCard {
        id: feedback
        objectName: "feedback"
        leftInset: root.episodesEdge
        compact: root.compact
        accent: root.accent
        Connections {
            target: playback
            function onMediaChanging(next) {
                feedback.dismiss()
                toolPopup.close()
                // The drawer stays for the file chosen there, and for the one a look-up goes back to.
                if (!next || (episodes.item?.chosen !== next && lookBack.from.path !== next)) root.showEpisodes = false
                if (episodes.item) episodes.item.chosen = ""
                // A look-up that began in History goes back to the same search.
                home.returning = !next && !!lookBack.from.history
                navigation.close()
                downloads.close()
                whatsNew.close()
                root.closeSync()
            }
            function onIndicatorRequested(symbol, text, progress) {
                if (!root.miniPlayer) feedback.show(symbol, text, progress)
            }
            function onSeekRequested(target, forward) {
                if (root.miniPlayer) return
                feedback.show(forward ? "skipForward" : "skipBack",
                              rail.clock(target) + " / " + rail.clock(playback.duration),
                              target / playback.duration, nav.chapterTitle(target))
            }
        }
    }
    // Says which file is opening while its drive takes its time. It leaves the place to any other notice.
    FeedbackCard {
        id: openingCard
        objectName: "openingCard"
        leftInset: root.episodesEdge
        compact: root.compact
        accent: root.accent
        symbol: "playCircle"
        message: playback.openingName ? qsTr("Opening %1…").arg(playback.openingName) : ""
        shown: playback.openingName.length > 0 && !feedback.shown && !home.visible && !root.miniPlayer
        // Older versions of Qt can't announce it.
        onMessageChanged: if (openingCard.message && Accessible.announce) Accessible.announce(openingCard.message)
    }
    Binding {
        target: prefs; property: "floatingControls"
        value: root.loaded && rail.floating
    }
    Binding {
        target: prefs; property: "clearance"
        // As a drawer docks, the viewport itself takes over the rail's space.
        value: rail.floating && root.loaded && root.height > 0
               ? (rail.height + 8) * rail.reveal * (1 - root.editProgress) * 100 / root.height : 0
    }
    Shortcut {
        objectName: "escape"; sequence: "Escape"; enabled: !next.visible && !toolPopup.visible && !root.keysBlocked && !home.editing && !root.syncEditing && !root.clipTyping
        onActivated: {
            if (wave.item?.gesture) wave.item.cancelDrag()
            else if (wave.item?.drifting) wave.item.endDrift()
            else if (root.showEpisodes) root.showEpisodes = false
            else if (syncMotion.opened) syncMotion.opened = false
            else if (side.opened) root.openSync(false)
            else if (clips.editing) clips.toggle()
            else shell.restore()
        }
    }
    Shortcut { objectName: "openFile"; sequences: [StandardKey.Open]; enabled: !root.keysBlocked && !next.visible; onActivated: playback.chooseFile() }
    readonly property bool canToggleSync: loaded && !compact && !keysBlocked && !next.visible
    // An audio-only file has no picture to match.
    readonly property bool canSyncAudio: canToggleSync && playback.hasVideo
    Shortcut {
        objectName: "toggleVisualSync"; sequence: "Ctrl+S"; enabled: root.canToggleSync; autoRepeat: false
        onActivated: {
            if (syncMotion.opened) syncMotion.opened = false
            else root.openSync(true, !subtitleSync.hasTrack && wave.load().hasAudio)
        }
    }
    Shortcut {
        objectName: "toggleSubtitleTiming"; sequence: "Ctrl+Alt+S"; autoRepeat: false
        enabled: root.transcriptEnabled && root.canToggleSync
        onActivated: root.openSync(false)
    }
    Shortcut { sequence: "Ctrl+Alt+E"; enabled: root.canControl && !compact; onActivated: clips.toggle() }
    Shortcut { sequence: "Alt+["; enabled: root.canControl && !compact; onActivated: clips.markStart() }
    Shortcut { sequence: "Alt+]"; enabled: root.canControl && !compact; onActivated: clips.markEnd() }
    Shortcut { sequence: "Ctrl+Shift+D"; enabled: root.canControl; onActivated: downloads.open() }
    Shortcut { sequence: "Ctrl+Shift+O"; enabled: root.canControl; onActivated: playback.chooseSubtitles() }
    Shortcut { sequence: "Ctrl+Shift+H"; enabled: root.canControl; onActivated: playback.showHistory() }
    Shortcut { sequence: "Ctrl+R"; enabled: root.canControl; onActivated: playback.reveal() }
    Shortcut { sequence: "Ctrl+,"; enabled: !root.keysBlocked && !next.visible; onActivated: settings.open() }
    Shortcut { sequence: "Ctrl+/"; enabled: !root.keysBlocked && !next.visible; onActivated: help.open() }
    Shortcut {
        sequence: "Ctrl+W"; autoRepeat: false
        enabled: Qt.platform.os !== "osx" && !root.keysBlocked
        onActivated: root.Window.window.close()
    }
    QuitKey {}
    Shortcut { sequence: "Ctrl+E"; enabled: root.loaded && !root.compact && !root.keysBlocked && !next.visible; onActivated: root.showEpisodes = !root.showEpisodes }
    Shortcut { objectName: "togglePlayback"; sequence: "F8"; autoRepeat: false; enabled: root.canControl; onActivated: playback.togglePause() }
    Keys.onPressed: event => {
        if (!root.modalOpen && event.matches(StandardKey.Close)) {
            event.accepted = true
            if (!event.isAutoRepeat) root.Window.window.close()
            return
        }
        if (!root.canControl || toolPopup.visible) return
        const modifiers = event.modifiers & ~Qt.KeypadModifier
        if (modifiers === Qt.AltModifier || modifiers === (Qt.AltModifier | Qt.ShiftModifier)) {
            if (event.key === Qt.Key_Up || event.key === Qt.Key_Down)
                playback.adjustSpeed(event.key === Qt.Key_Up ? 1 : -1, modifiers !== Qt.AltModifier)
            else if (event.key === Qt.Key_Backspace && modifiers === Qt.AltModifier) playback.speed = 1
            else return
            event.accepted = true
            return
        }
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
    Shortcut { objectName: "skipKey"; sequence: "I"; enabled: root.canControl; onActivated: segments.skip() }
    Shortcut { objectName: "cycleLoop"; sequence: "L"; autoRepeat: false; enabled: root.canControl && !clips.editing; onActivated: abLoop.cycle() }
    Shortcut { sequence: "M"; enabled: root.canControl; onActivated: playback.toggleMute() }
    Shortcut { sequences: ["P", "F7"]; autoRepeat: false; enabled: root.canControl; onActivated: playback.stepEpisode(-1) }
    Shortcut { sequences: ["N", "F9"]; autoRepeat: false; enabled: root.canControl; onActivated: playback.stepEpisode(1) }
    Shortcut { sequence: "A"; enabled: root.canControl; onActivated: playback.cycleTrack(true) }
    Shortcut {
        objectName: "captureFrame"; sequence: "C"; autoRepeat: false
        enabled: root.canSaveScreenshot; onActivated: root.saveScreenshot()
    }
    Shortcut {
        objectName: "captureFrameWithSubtitles"; sequence: "Shift+C"; autoRepeat: false
        enabled: root.canSaveScreenshot; onActivated: playback.saveScreenshot(prefs.screenshotFolder, true)
    }
    Shortcut {
        objectName: "cycleAspect"; sequence: "R"; autoRepeat: false
        enabled: root.canControl && playback.hasVideo
        onActivated: playback.chooseAspect((playback.aspectIndex + 1) % playback.aspectRatios.length)
    }
    Shortcut { sequence: "S"; enabled: root.canControl; onActivated: playback.cycleTrack(false) }
    Shortcut { sequence: "["; enabled: root.canControl; onActivated: playback.setDelay(false, playback.subtitleDelay - 0.1) }
    Shortcut { sequence: "]"; enabled: root.canControl; onActivated: playback.setDelay(false, playback.subtitleDelay + 0.1) }
    Shortcut { sequence: "Shift+["; enabled: root.canControl; onActivated: playback.setDelay(true, playback.audioDelay - 0.1) }
    Shortcut { sequence: "Shift+]"; enabled: root.canControl; onActivated: playback.setDelay(true, playback.audioDelay + 0.1) }
    Shortcut {
        objectName: "toggleCompactShortcut"; sequence: "Ctrl+Alt+P"; autoRepeat: false
        enabled: root.canControl && (playback.hasVideo || playback.audioOnly)
        onActivated: shell.toggleCompact()
    }
    Shortcut { sequences: ["F", "Meta+Ctrl+F"]; enabled: root.canControl; onActivated: shell.toggleFullscreen() }
    Shortcut {
        sequence: "Ctrl+F"; enabled: root.canControl || (root.syncEditing && !root.keysBlocked && !next.visible)
        onActivated: if (syncMotion.opened) wave.item.focusSearch(); else shell.toggleFullscreen()
    }
    Shortcut {
        objectName: "undoSyncShift"; sequence: "Ctrl+Z"; enabled: root.canControl && syncMotion.opened && !wave.item.gesture && subtitleSync.canUndo
        onActivated: subtitleSync.undo()
    }
}
