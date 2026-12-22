import QtQuick

// The window's menu bar on Linux and Windows. It draws the titles; MenuBarStrip opens
// the menus, the same QMenus that macOS shows in its global menu bar.
Item {
    id: strip
    // The player's root item, whose state gates the keyboard.
    required property Item player
    required property QtObject controller
    // The menu titles, with & before each mnemonic letter.
    required property list<string> titles
    // Alt on its own hides the bar or brings it back; the choice is kept between launches.
    readonly property bool hiddenByUser: prefs.appearance.menuBarHidden ?? false
    readonly property bool windowed: !shell.fullscreen && !shell.compact
    readonly property bool shown: windowed && !hiddenByUser
    // Alt, F10 and Alt with a title's letter show a hidden bar over the video. Alt
    // hides it again, as does closing a menu opened from it.
    property bool peeking: false
    onWindowedChanged: peeking = false
    // The menu that is open, set by MenuBarStrip.
    property int openIndex: -1
    readonly property bool menuOpen: openIndex >= 0
    // Only this much is taken from the player, so a peeking bar lies over the video.
    width: parent ? parent.width : 0
    height: shown ? row.implicitHeight + 1 : 0

    onMenuOpenChanged: if (!menuOpen) Qt.callLater(() => { if (!menuOpen) peeking = false })
    Binding { target: strip.player; property: "menuBarOpen"; value: strip.menuOpen }

    // Called by MenuBarStrip when Alt is pressed and released with nothing in between.
    // Full screen and Picture in Picture only show the bar for a moment, without changing the choice.
    function toggle() {
        if (menuOpen) return
        if (windowed) prefs.appearance = Object.assign({}, prefs.appearance, {menuBarHidden: !hiddenByUser})
        else peeking = !peeking
    }
    Shortcut {
        sequence: "F10"
        enabled: strip.player.canOpenMenu && !strip.menuOpen
        onActivated: strip.controller.open(0, true)
    }
    Repeater {
        model: strip.titles
        Item {
            required property string modelData
            required property int index
            Shortcut {
                sequence: "Alt+" + modelData.charAt(modelData.indexOf("&") + 1)
                enabled: strip.player.canOpenMenu && !strip.menuOpen
                onActivated: strip.controller.open(index, true)
            }
        }
    }

    Rectangle {
        id: bar
        objectName: "menuBar"
        visible: strip.shown || strip.peeking
        width: parent.width
        height: row.implicitHeight + 1
        color: ui.background
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: ui.border }
        Row {
            id: row
            x: 4
            Repeater {
                model: strip.titles
                Rectangle {
                    id: title
                    required property string modelData
                    required property int index
                    objectName: "menuTitle_" + index
                    implicitWidth: caption.implicitWidth + 20
                    implicitHeight: caption.implicitHeight + 10
                    width: implicitWidth; height: implicitHeight
                    radius: 6
                    color: strip.openIndex === index ? ui.track : pointer.containsMouse ? ui.field : "transparent"
                    Accessible.role: Accessible.MenuItem
                    Accessible.name: caption.text
                    Text {
                        id: caption
                        anchors.centerIn: parent
                        text: title.modelData.replace("&", "")
                        font.pixelSize: 13; font.weight: Font.Medium
                        color: ui.text
                    }
                    MouseArea {
                        id: pointer
                        anchors.fill: parent
                        hoverEnabled: true
                        onPressed: strip.controller.open(title.index, false)
                    }
                }
            }
        }
    }
}
