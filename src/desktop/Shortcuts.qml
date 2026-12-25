import QtQuick
import QtQuick.Controls.Basic

PanelPopup {
    id: panel
    objectName: "shortcutsPopup"
    required property color accent
    required property bool transcriptEnabled
    readonly property bool mac: Qt.platform.os === "osx"
    readonly property bool windows: Qt.platform.os === "windows"
    readonly property string primary: mac ? "⌘ " : "Ctrl+"
    readonly property string alt: mac ? "⌥ " : "Alt+"
    readonly property string shift: mac ? "⇧ " : "Shift+"
    readonly property string altShift: mac ? shift + alt : alt + shift
    readonly property string resetSpeedKeys: alt + (mac ? "⌫" : qsTr("Backspace"))
    readonly property string primaryShift: mac ? shift + primary : primary + shift
    readonly property string primaryAlt: mac ? alt + primary : primary + alt
    readonly property bool wide: width >= 726
    modal: true
    focus: true
    anchors.centerIn: parent
    padding: wide ? 28 : 16
    width: Math.min(parent.width - 16, 760)
    height: Math.min(parent.height - 16, entries.height + 2 * padding + header.height + footer.height + 40)
    background: Rectangle { color: ui.background; border.color: ui.border; radius: 15 }
    onOpened: {
        list.contentY = 0
        list.forceActiveFocus()
    }

    component Section: Text {
        width: parent.width
        topPadding: 15; bottomPadding: 3
        color: panel.accent
        font.pixelSize: 13; font.weight: Font.DemiBold
        wrapMode: Text.Wrap
        Accessible.role: Accessible.Heading
    }
    component Entry: Item {
        id: row
        required property string action
        required property string keys
        readonly property bool stacked: width - cap.width < 116
        width: parent.width
        height: stacked ? name.height + cap.height + 4 : Math.max(name.height, cap.height)
        Accessible.role: Accessible.StaticText
        Accessible.name: action + ", " + keys
        Text {
            id: name
            y: row.stacked ? 0 : (row.height - height) / 2
            width: row.stacked ? row.width : row.width - cap.width - 10
            text: row.action; font.pixelSize: 13; color: ui.text
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }
        Rectangle {
            id: cap
            anchors.right: parent.right
            y: row.stacked ? name.height + 4 : (row.height - height) / 2
            width: Math.min(binding.implicitWidth + 14, row.width)
            height: binding.height + 8
            radius: 5; color: ui.surface(.06)
            Text {
                id: binding
                anchors.centerIn: parent
                width: parent.width - 14
                text: row.keys; font.pixelSize: 12; font.weight: Font.Medium
                font.family: panel.mac ? "Menlo" : panel.windows ? "Consolas" : "monospace"
                color: ui.text; wrapMode: Text.Wrap
                Accessible.ignored: true
            }
        }
    }
    contentItem: Item {
        Row {
            id: header
            width: parent.width
            spacing: 12
            Glyph { symbol: "keyboard"; ink: panel.accent; width: 36; height: 30 }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: header.width - 48
                text: qsTr("Keyboard shortcuts")
                font.pixelSize: panel.wide ? 20 : 17; font.weight: Font.DemiBold
                color: ui.text; wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
            }
        }
        Flickable {
            id: list
            objectName: "shortcutList"
            anchors { top: header.bottom; bottom: footer.top; left: parent.left; right: parent.right; margins: 0; topMargin: 20; bottomMargin: 20 }
            contentWidth: width; contentHeight: entries.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                id: scrollbar
                policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
            activeFocusOnTab: true
            Accessible.name: qsTr("Keyboard shortcuts")
            function scrollTo(y) { contentY = Math.max(0, Math.min(contentHeight - height, y)) }
            Keys.onUpPressed: scrollTo(contentY - 32)
            Keys.onDownPressed: scrollTo(contentY + 32)
            Keys.onPressed: event => {
                switch (event.key) {
                case Qt.Key_Home: scrollTo(0); break
                case Qt.Key_End: scrollTo(contentHeight); break
                case Qt.Key_PageUp: scrollTo(contentY - height + 24); break
                case Qt.Key_PageDown: scrollTo(contentY + height - 24); break
                default: return
                }
                event.accepted = true
            }
            Grid {
                id: entries
                // Reserve the gutter. Wrapping text changes the popup height,
                // so measuring it cannot depend on whether scrolling is needed.
                width: list.width - scrollbar.implicitWidth - 4
                columns: panel.wide ? 2 : 1
                columnSpacing: 32; rowSpacing: 24
                Column {
                    width: panel.wide ? (entries.width - entries.columnSpacing) / 2 : entries.width
                    spacing: 8
                    Section { text: qsTr("Playback"); topPadding: 0 }
                    Entry { action: qsTr("Play / pause"); keys: qsTr("Space / F8") }
                    Entry { action: qsTr("Slower / faster (1×)"); keys: panel.alt + qsTr("↓ / ↑ or scroll") }
                    Entry { action: qsTr("Slower / faster (0.1×)"); keys: panel.altShift + qsTr("↓ / ↑ or scroll") }
                    Entry { action: qsTr("Normal speed (1.000×)"); keys: panel.resetSpeedKeys }
                    Entry { action: qsTr("Seek backward / forward 10s"); keys: "← / →" }
                    Entry { action: qsTr("Seek backward / forward 5s"); keys: panel.shift + "← / " + panel.shift + "→" }
                    Entry { action: qsTr("Volume up / down"); keys: qsTr("↑ / ↓ or scroll") }
                    Entry { action: qsTr("Mute / unmute"); keys: "M" }
                    Entry { action: qsTr("Jump to time"); keys: panel.primary + "J" }
                    Entry { action: qsTr("Skip intro or outro"); keys: "I" }
                    Entry { action: qsTr("Loop a passage (start, end, clear)"); keys: "L" }
                    Entry { action: qsTr("Adjust loop start or end"); keys: qsTr("Drag on timeline") }
                    Entry { action: qsTr("Previous / next frame"); keys: ", / ." }
                    Entry { action: qsTr("Previous / next chapter"); keys: panel.alt + "← / →" }

                    Section { text: qsTr("Files") }
                    Entry { action: qsTr("Open media"); keys: panel.primary + "O" }
                    Entry { action: qsTr("Playback history"); keys: panel.primaryShift + "H" }
                    Entry { action: qsTr("Episode sidebar"); keys: panel.primary + "E" }
                    Entry { action: qsTr("Previous / next file"); keys: "P / N · F7 / F9" }
                    Entry { action: qsTr("At end, load next / history"); keys: panel.mac ? "Return / Esc" : "Enter / Esc" }
                    Entry { action: panel.mac ? qsTr("Show in Finder") : panel.windows ? qsTr("Show in Explorer") : qsTr("Show in folder"); keys: panel.primary + "R" }
                    Entry { action: qsTr("Close window"); keys: panel.primary + "W" }

                    Section { text: qsTr("Bookmarks") }
                    Entry { action: qsTr("Bookmark current time"); keys: "B" }
                    Entry { action: qsTr("Bookmark a time"); keys: panel.primary + "B" }
                    Entry { action: qsTr("Remove nearest bookmark"); keys: panel.shift + "B" }
                    Entry { action: qsTr("Previous / next bookmark"); keys: panel.shift + "P / " + panel.shift + "N" }
                }
                Column {
                    width: panel.wide ? (entries.width - entries.columnSpacing) / 2 : entries.width
                    spacing: 8
                    Section { text: qsTr("Audio & subtitles"); topPadding: 0 }
                    Entry { action: qsTr("Next audio track"); keys: "A" }
                    Entry { action: qsTr("Next subtitle track / Off"); keys: "S" }
                    Entry { action: qsTr("Open subtitle file"); keys: panel.primaryShift + "O" }
                    Entry { action: qsTr("Find subtitles online"); keys: panel.primaryShift + "D" }
                    Entry { visible: panel.transcriptEnabled; action: qsTr("Subtitle timing panel"); keys: panel.primaryAlt + "S" }
                    Entry { action: qsTr("Audio and subtitle sync"); keys: panel.primary + "S" }
                    Entry { action: qsTr("Subtitles earlier / later"); keys: "[ / ]" }
                    Entry { action: qsTr("Audio earlier / later"); keys: panel.shift + "[ / ]" }
                    Entry { action: qsTr("Find a line in visual sync"); keys: panel.primary + "F" }
                    Entry { action: qsTr("Undo audio or subtitle shift"); keys: panel.primary + "Z" }
                    Entry { action: qsTr("Move audio and subtitles together"); keys: panel.shift + qsTr("Drag") }
                    Entry { action: qsTr("Shift from selected line 0.1s / 0.01s"); keys: panel.primary + "← / → · " + panel.primaryShift + "← / →" }
                    Entry { action: qsTr("Stretch around the pinned line"); keys: panel.primary + "← / →" }

                    Section { text: qsTr("Screenshots & clips") }
                    Entry { action: qsTr("Save screenshot without subtitles"); keys: "C" }
                    Entry { action: qsTr("Save screenshot with subtitles"); keys: panel.shift + "C" }
                    Entry { action: qsTr("Mark clip start / end"); keys: panel.alt + "[ / " + panel.alt + "]" }
                    Entry { action: qsTr("Open or close the clip editor"); keys: panel.primaryAlt + "E" }
                    Entry { action: qsTr("Trim by frame / second"); keys: "← / → · " + panel.shift + "← / →" }

                    Section { text: qsTr("Window & app") }
                    Entry { action: qsTr("Cycle aspect ratio"); keys: "R" }
                    Entry { action: qsTr("Picture in picture / Mini player"); keys: panel.primaryAlt + "P" }
                    Entry { action: qsTr("Toggle fullscreen"); keys: panel.primary + "F / F" }
                    Entry { action: qsTr("Exit fullscreen, PiP or Mini player"); keys: "Esc" }
                    Entry { action: qsTr("Settings"); keys: panel.primary + "," }
                    Entry { visible: !panel.mac; action: qsTr("Open the menu bar"); keys: "F10" }
                    Entry { visible: !panel.mac; action: qsTr("Show or hide the menu bar"); keys: "Alt" }
                    Entry { action: qsTr("Keyboard shortcuts"); keys: panel.primary + "/" }
                    Entry { action: qsTr("Quit Player"); keys: panel.primary + "Q" }
                }
            }
        }
        Item {
            id: footer
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: Math.max(hint.height, done.height) + 20
            Rectangle { width: parent.width; height: 1; color: ui.border }
            Text {
                id: hint
                anchors { left: parent.left; right: done.left; rightMargin: 12; verticalCenter: done.verticalCenter }
                text: qsTr("Timing adjustments are 0.1 seconds.")
                font.pixelSize: 13; color: ui.muted; wrapMode: Text.Wrap
            }
            Button {
                id: done
                objectName: "closeShortcuts"
                anchors { right: parent.right; bottom: parent.bottom }
                text: qsTr("Done")
                horizontalPadding: 10; verticalPadding: 4
                background: Rectangle {
                    color: done.hovered ? ui.track : ui.field
                    radius: 5; border.color: done.visualFocus ? panel.accent : ui.border
                }
                contentItem: Text { text: done.text; color: ui.text; font.pixelSize: 13 }
                onClicked: panel.close()
            }
        }
    }
}
