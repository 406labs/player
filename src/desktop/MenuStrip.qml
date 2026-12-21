import QtQuick
import QtQuick.Controls.Basic

// The window's menu bar on Linux and Windows, drawn like the player's other menus.
// macOS uses its global menu bar instead, built in DesktopMenus.
Item {
    id: strip
    // The player's root item, whose state and commands the menus use.
    required property Item player
    // Alt on its own hides the bar or brings it back; the choice is kept between launches.
    readonly property bool hiddenByUser: prefs.appearance.menuBarHidden ?? false
    readonly property bool windowed: !shell.fullscreen && !shell.compact
    readonly property bool shown: windowed && !hiddenByUser
    // Alt, F10 and Alt with a title's letter show a hidden bar over the video. Alt
    // hides it again, as does closing a menu opened from it.
    property bool peeking: false
    onWindowedChanged: peeking = false
    readonly property bool menuOpen: file.visible || edit.visible || play.visible || view.visible || help.visible
    readonly property string primary: "Ctrl+"
    // Only this much is taken from the player, so a peeking bar lies over the video.
    width: parent ? parent.width : 0
    height: shown ? bar.implicitHeight : 0

    onMenuOpenChanged: if (!menuOpen) Qt.callLater(() => { if (!menuOpen) peeking = false })
    Binding { target: strip.player; property: "menuBarOpen"; value: strip.menuOpen }

    // Called by DesktopMenus when Alt is pressed and released with nothing in between.
    // Full screen and Picture in Picture only show the bar for a moment, without changing the choice.
    function toggle() {
        if (menuOpen) return
        if (windowed) prefs.appearance = Object.assign({}, prefs.appearance, {menuBarHidden: !hiddenByUser})
        else peeking = !peeking
    }
    function openMenu(index) {
        if (!player.canOpenMenu || menuOpen) return
        if (!shown) peeking = true
        bar.itemAt(index).triggered()
        // From the keyboard, start on the first command, as Down would.
        bar.menuAt(index).currentIndex = 0
    }
    Shortcut {
        sequence: "F10"
        enabled: strip.player.canOpenMenu && !strip.menuOpen
        onActivated: strip.openMenu(0)
    }
    // A visible bar answers its titles' mnemonics itself.
    Repeater {
        model: ["Alt+F", "Alt+E", "Alt+P", "Alt+V", "Alt+H"]
        Item {
            required property string modelData
            required property int index
            Shortcut {
                sequence: modelData
                enabled: !strip.shown && strip.player.canOpenMenu && !strip.menuOpen
                onActivated: strip.openMenu(index)
            }
        }
    }

    component BarMenu: Menu {
        margins: 6; padding: 6; dim: false
        width: Math.min(strip.width - 2 * margins, 300)
        height: Math.min(implicitHeight, strip.player.height - 2 * margins)
        background: MenuPanel {}
    }

    MenuBar {
        id: bar
        visible: strip.shown || strip.peeking
        width: parent.width
        leftPadding: 4; rightPadding: 4
        background: Rectangle {
            color: ui.background
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: ui.border }
        }
        delegate: MenuBarItem {
            id: title
            objectName: "menuTitle_" + text.replace("&", "")
            horizontalPadding: 10; verticalPadding: 5
            contentItem: Text {
                text: title.text.replace("&", "")
                font.pixelSize: 13; font.weight: Font.Medium
                color: ui.text
                verticalAlignment: Text.AlignVCenter
            }
            background: Rectangle {
                radius: 6
                color: title.highlighted ? ui.track : title.hovered ? ui.field : "transparent"
            }
        }

        BarMenu {
            id: file
            title: qsTr("&File")
            MenuCommand {
                glyph: "folder"; text: qsTr("Open File…"); keys: strip.primary + "O"
                enabled: strip.player.canOpenMenu; onTriggered: playback.chooseFile()
            }
            MenuCommand {
                glyph: "cc"; text: qsTr("Open Subtitle File…"); keys: strip.primary + "Shift+O"
                enabled: strip.player.canControl; onTriggered: playback.chooseSubtitles()
            }
            MenuCommand {
                glyph: "search"; text: qsTr("Find Subtitles Online…"); keys: strip.primary + "Shift+D"
                enabled: strip.player.canControl; onTriggered: strip.player.openDownloads()
            }
            MenuDivider {}
            MenuCommand {
                glyph: "scissors"; keys: strip.primary + "Alt+E"
                text: strip.player.clipEditing ? qsTr("Close Clip Editor") : qsTr("Export Clip…")
                enabled: strip.player.canEditClip; onTriggered: strip.player.toggleClipEditor()
            }
            MenuCommand {
                glyph: "history"; text: qsTr("Playback History"); keys: strip.primary + "Shift+H"
                enabled: strip.player.canControl; onTriggered: playback.showHistory()
            }
            MenuDivider {}
            MenuCommand {
                glyph: "sliders"; text: qsTr("Settings…"); keys: strip.primary + ","
                enabled: strip.player.canOpenMenu; onTriggered: strip.player.openSettings()
            }
            MenuCommand {
                glyph: "close"; text: qsTr("Close Window"); keys: strip.primary + "W"
                onTriggered: {
                    if (strip.player.settingsOpen) strip.player.closeSettings()
                    else if (!strip.player.modalOpen) strip.Window.window.close()
                }
            }
            MenuCommand { glyph: "powerplug"; text: qsTr("Quit"); keys: strip.primary + "Q"; onTriggered: Qt.quit() }
        }

        BarMenu {
            id: edit
            title: qsTr("&Edit")
            // The text field that had the keys before this menu took them.
            property Item target
            onAboutToShow: target = strip.Window.activeFocusItem
            component EditCommand: MenuCommand {
                required property string method
                enabled: edit.target !== null && typeof edit.target[method] === "function"
                onTriggered: edit.target[method]()
            }
            EditCommand { method: "undo"; glyph: "undo"; text: qsTr("Undo"); keys: strip.primary + "Z" }
            EditCommand { method: "redo"; glyph: ""; text: qsTr("Redo"); keys: strip.primary + "Shift+Z" }
            MenuDivider {}
            EditCommand { method: "cut"; glyph: "scissors"; text: qsTr("Cut"); keys: strip.primary + "X" }
            EditCommand { method: "copy"; glyph: ""; text: qsTr("Copy"); keys: strip.primary + "C" }
            EditCommand { method: "paste"; glyph: ""; text: qsTr("Paste"); keys: strip.primary + "V" }
            EditCommand { method: "selectAll"; glyph: ""; text: qsTr("Select All"); keys: strip.primary + "A" }
        }

        BarMenu {
            id: play
            title: qsTr("&Playback")
            width: Math.min(strip.width - 2 * margins, 390)
            component PlayCommand: MenuCommand { enabled: strip.player.canControl }
            PlayCommand {
                glyph: playback.paused || !playback.loaded ? "play" : "pause"
                text: playback.paused || !playback.loaded ? qsTr("Play") : qsTr("Pause")
                keys: qsTr("Space"); onTriggered: playback.togglePause()
            }
            PlayCommand { glyph: "back10"; text: qsTr("Back 10 Seconds"); keys: "←"; onTriggered: playback.skip(-10) }
            PlayCommand { glyph: "forward10"; text: qsTr("Forward 10 Seconds"); keys: "→"; onTriggered: playback.skip(10) }
            PlayCommand { glyph: "earlier"; text: qsTr("Previous Frame"); keys: ","; onTriggered: nav.frame(-1) }
            PlayCommand { glyph: "later"; text: qsTr("Next Frame"); keys: "."; onTriggered: nav.frame(1) }
            MenuDivider {}
            MenuCommand {
                glyph: "previous"; text: qsTr("Previous File"); keys: "P"
                enabled: strip.player.canStep && playback.hasPrevious; onTriggered: playback.stepEpisode(-1)
            }
            MenuCommand {
                glyph: "next"; text: qsTr("Next File"); keys: "N"
                enabled: strip.player.canStep && playback.hasNext; onTriggered: playback.stepEpisode(1)
            }
            PlayCommand {
                glyph: "target"; text: qsTr("Jump to Time, Chapters and Bookmarks…"); keys: strip.primary + "J"
                onTriggered: strip.player.jumpToTime()
            }
            PlayCommand { glyph: "bookmark"; text: qsTr("Add Bookmark"); keys: "B"; onTriggered: nav.markCurrent() }
            MenuDivider {}
            PlayCommand {
                glyph: playback.volume ? "muted" : "volume"
                text: playback.volume ? qsTr("Mute") : qsTr("Unmute")
                keys: "M"; onTriggered: playback.toggleMute()
            }
            PlayCommand { glyph: "audio"; text: qsTr("Next Audio Track"); keys: "A"; onTriggered: playback.cycleTrack(true) }
            PlayCommand { glyph: "cc"; text: qsTr("Next Subtitle Track"); keys: "S"; onTriggered: playback.cycleTrack(false) }
        }

        BarMenu {
            id: view
            title: qsTr("&View")
            readonly property bool active: strip.player.canControl
            // A tick marks a view that is on.
            component Toggle: MenuCommand { property bool on; glyph: on ? "tick" : "" }
            // Menu creates the parent row of a nested menu with this delegate.
            delegate: MenuCommand {
                glyph: "video"
                palette.windowText: active ? ui.accentInk : ui.text
            }
            BarMenu {
                title: qsTr("Aspect Ratio")
                width: Math.min(strip.width - 2 * margins, 150)
                enabled: view.active && playback.hasVideo
                Repeater {
                    model: playback.aspectRatios
                    MenuCommand {
                        required property int index
                        required property string modelData
                        text: modelData; glyph: "tick"; indicator: null
                        checkable: true; autoExclusive: true
                        checked: playback.aspectIndex === index
                        onTriggered: playback.chooseAspect(index)
                    }
                }
            }
            Toggle {
                text: qsTr("Episodes"); keys: strip.primary + "E"
                on: strip.player.showEpisodes
                enabled: view.active && !strip.player.compact
                onTriggered: strip.player.showEpisodes = !strip.player.showEpisodes
            }
            Toggle {
                text: qsTr("Visual Subtitle Sync"); keys: strip.primary + "S"
                on: strip.player.visualSyncOpen
                enabled: strip.player.canToggleSync; onTriggered: strip.player.toggleVisualSync()
            }
            Toggle {
                text: qsTr("Audio Sync")
                on: strip.player.audioSyncOpen
                enabled: strip.player.canSyncAudio; onTriggered: strip.player.toggleAudioSync()
            }
            Toggle {
                text: playback.audioOnly ? qsTr("Mini Player") : qsTr("Picture in Picture"); keys: strip.primary + "Alt+P"
                on: strip.player.compact
                enabled: view.active && (playback.hasVideo || playback.audioOnly)
                onTriggered: strip.player.toggleCompact()
            }
            Toggle {
                text: qsTr("Full Screen"); keys: "F"
                on: strip.player.fullscreen
                enabled: view.active && !strip.player.compact; onTriggered: strip.player.toggleFullscreen()
            }
        }

        BarMenu {
            id: help
            title: qsTr("&Help")
            component HelpCommand: MenuCommand { enabled: strip.player.canOpenMenu }
            HelpCommand { glyph: "playCircle"; text: qsTr("About Player"); onTriggered: strip.player.openAbout() }
            HelpCommand { glyph: "refresh"; text: qsTr("Check for Updates…"); onTriggered: strip.player.checkUpdates() }
            HelpCommand { glyph: "leaf"; text: qsTr("What’s New in Player"); onTriggered: strip.player.openWhatsNew() }
            HelpCommand {
                glyph: "keyboard"; text: qsTr("Keyboard Shortcuts"); keys: strip.primary + "/"
                onTriggered: strip.player.openShortcuts()
            }
        }
    }
}
