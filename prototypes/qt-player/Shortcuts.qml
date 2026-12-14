import QtQuick
import QtQuick.Controls.Basic

PanelPopup {
    id: panel
    objectName: "shortcutsPopup"
    required property color accent
    required property bool transcriptEnabled
    readonly property bool mac: Qt.platform.os === "osx"
    readonly property string primary: mac ? qsTr("Command") : qsTr("Ctrl")
    readonly property string alt: mac ? qsTr("Option") : qsTr("Alt")
    modal: true
    focus: true
    anchors.centerIn: parent
    padding: 14
    width: Math.min(parent.width - 16, 510)
    height: Math.min(parent.height - 16, 580)
    background: Rectangle { color: ui.panel; border.color: ui.border; radius: 12 }
    onOpened: {
        list.contentY = 0
        list.forceActiveFocus()
    }

    component Section: Text {
        width: entries.width
        topPadding: 14; bottomPadding: 5
        color: panel.accent
        font.pixelSize: 13; font.bold: true
        wrapMode: Text.Wrap
        Accessible.role: Accessible.Heading
    }
    component Entry: Item {
        id: row
        required property string action
        required property string keys
        readonly property bool stacked: width < 360 || name.implicitWidth + binding.implicitWidth + 18 > width
        width: entries.width
        height: (stacked ? name.height + binding.height + 3 : Math.max(name.height, binding.height)) + 10
        Accessible.role: Accessible.StaticText
        Accessible.name: action + ", " + keys
        Text {
            id: name
            y: 5
            width: row.stacked ? row.width : row.width - binding.width - 12
            text: row.action; font.pixelSize: 13; color: ui.text
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }
        Text {
            id: binding
            x: row.stacked ? 0 : row.width - width
            y: row.stacked ? name.y + name.height + 3 : 5
            width: Math.min(implicitWidth, row.width)
            text: row.keys; font.pixelSize: 13; font.weight: Font.Medium
            color: ui.muted; wrapMode: Text.Wrap
            Accessible.ignored: true
        }
    }
    contentItem: Item {
        Item {
            id: header
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: 32
            Text {
                anchors { left: parent.left; right: closeButton.left; verticalCenter: parent.verticalCenter }
                text: qsTr("Keyboard shortcuts")
                font.pixelSize: 16; font.bold: true; color: ui.text
                elide: Text.ElideRight
                Accessible.role: Accessible.Heading
            }
            Button {
                id: closeButton
                objectName: "closeShortcuts"
                anchors.right: parent.right
                width: 32; height: 32
                text: "×"; Accessible.name: qsTr("Close shortcuts")
                background: Rectangle {
                    color: closeButton.hovered ? ui.track : ui.field
                    radius: 6; border.color: closeButton.visualFocus ? panel.accent : "transparent"
                }
                contentItem: Text {
                    text: closeButton.text; color: ui.text; font.pixelSize: 18
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                }
                onClicked: panel.close()
            }
        }
        Flickable {
            id: list
            objectName: "shortcutList"
            anchors { top: header.bottom; bottom: parent.bottom; left: parent.left; right: parent.right }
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
            Column {
                id: entries
                width: list.width - scrollbar.width - 5
                Section { text: qsTr("Playback") }
                Entry { visible: !panel.mac; action: qsTr("Application menu"); keys: "F10" }
                Entry { action: qsTr("Play or pause"); keys: qsTr("Space or F8") }
                Entry { action: qsTr("Back or forward 10 seconds"); keys: "← / →" }
                Entry { action: qsTr("Back or forward 5 seconds"); keys: "Shift + ← / →" }
                Entry { action: qsTr("Previous or next frame"); keys: ", / ." }
                Entry { action: qsTr("Previous or next chapter"); keys: panel.alt + " + ← / →" }
                Entry { action: qsTr("Jump to time"); keys: panel.primary + " + J" }
                Section { text: qsTr("Episodes") }
                Entry { action: qsTr("Episodes and chapters sidebar"); keys: panel.primary + " + E" }
                Entry { action: qsTr("Skip intro or outro"); keys: "I" }
                Entry { action: qsTr("Previous episode"); keys: qsTr("P or F7") }
                Entry { action: qsTr("Next episode"); keys: qsTr("N or F9") }
                Entry { action: qsTr("Load next at the end prompt"); keys: panel.mac ? qsTr("Return") : qsTr("Enter") }
                Entry { action: qsTr("Back to history at the end prompt"); keys: "Esc" }
                Section { text: qsTr("Bookmarks") }
                Entry { action: qsTr("Bookmark current time"); keys: "B" }
                Entry { action: qsTr("Bookmark a time"); keys: panel.primary + " + B" }
                Entry { action: qsTr("Remove nearby bookmark"); keys: "Shift + B" }
                Entry { action: qsTr("Previous or next bookmark"); keys: "Shift + P / N" }
                Section { text: qsTr("Audio and subtitles") }
                Entry { action: qsTr("Volume up or down"); keys: "↑ / ↓" }
                Entry { action: qsTr("Mute or restore volume"); keys: "M" }
                Entry { action: qsTr("Cycle audio tracks"); keys: "A" }
                Entry { action: qsTr("Cycle subtitles or turn off"); keys: "S" }
                Entry { action: qsTr("Subtitles earlier or later by 0.1 s"); keys: "[ / ]" }
                Entry { action: qsTr("Audio earlier or later by 0.1 s"); keys: "Shift + [ / ]" }
                Entry { action: qsTr("Find subtitles online"); keys: panel.primary + " + Shift + D" }
                Entry { action: qsTr("Open subtitle file"); keys: panel.primary + " + Shift + O" }
                Entry { visible: panel.transcriptEnabled; action: qsTr("Subtitle timing"); keys: panel.primary + " + " + panel.alt + " + S" }
                Entry { action: qsTr("Visual sync"); keys: panel.primary + " + S" }
                Entry { action: qsTr("Find a line in visual sync"); keys: panel.primary + " + F" }
                Entry { action: qsTr("Undo subtitle shift"); keys: panel.primary + " + Z" }
                Entry { action: qsTr("Focused waveform, shift by 0.1 s or 0.01 s"); keys: "← / → · Shift + ← / →" }
                Entry { action: qsTr("Shift from selected subtitle onward"); keys: panel.primary + " + ← / →" }
                Section { text: qsTr("Clips") }
                Entry { action: qsTr("Mark clip start or end"); keys: panel.alt + " + [ / ]" }
                Entry { action: qsTr("Export clip"); keys: panel.primary + " + " + panel.alt + " + E" }
                Entry { action: qsTr("Focused trim handle, one frame or one second"); keys: "← / → · Shift + ← / →" }
                Section { text: qsTr("Files and windows") }
                Entry { action: qsTr("Open file"); keys: panel.primary + " + O" }
                Entry { action: qsTr("Playback history"); keys: panel.primary + " + Shift + H" }
                Entry { action: qsTr("Show file in folder"); keys: panel.primary + " + R" }
                Entry { action: qsTr("Picture in picture"); keys: panel.primary + " + " + panel.alt + " + P" }
                Entry {
                    action: qsTr("Full screen")
                    keys: panel.mac ? qsTr("F, Command + F or Control + Command + F") : qsTr("F, Ctrl + F or Meta + Ctrl + F")
                }
                Entry { action: qsTr("Dismiss or restore window"); keys: "Esc" }
                Entry { action: qsTr("Settings"); keys: panel.primary + " + ," }
                Entry { action: qsTr("Keyboard shortcuts"); keys: panel.primary + " + /" }
                Entry { action: qsTr("Close window"); keys: panel.primary + " + W" }
                Entry { action: qsTr("Quit"); keys: panel.primary + " + Q" }
            }
        }
    }
}
