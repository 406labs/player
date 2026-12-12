import QtQuick
import QtQuick.Controls.Basic

Popup {
    id: panel
    objectName: "navigation"
    required property color accent
    required property bool shortcutsEnabled
    property bool bookmarking: false
    property int editing: -1
    anchors.centerIn: parent
    width: Math.min(416, parent.width - 20)
    height: Math.min(parent.height - 20, content.height + padding * 2)
    padding: 14
    modal: true
    focus: true
    background: Rectangle { color: ui.panel; border.color: ui.border; radius: 10 }

    function show() { beginEntry(false, -1) }
    function beginEntry(bookmark, index) {
        bookmarking = bookmark
        editing = index
        const item = index >= 0 ? nav.bookmarks[index] : null
        time.text = item ? nav.timestamp(item.time, true)
                         : bookmark && playback.position > 0 ? nav.timestamp(playback.position, true) : ""
        label.text = item && item.label ? item.label : ""
        error.text = ""
        open()
        scroll.contentItem.contentY = 0
        time.forceActiveFocus()
        time.selectAll()
    }
    function submit() {
        let target = nav.parseTime(time.text)
        if (target < 0) {
            error.text = qsTr("Enter a time between 0:00 and %1.").arg(nav.timestamp(playback.duration))
            return
        }
        if (bookmarking) {
            if (editing >= 0 && time.text === nav.timestamp(nav.bookmarks[editing].time, true))
                target = nav.bookmarks[editing].time
            if (!nav.mark(target, label.text, editing)) {
                error.text = qsTr("There's already a bookmark at this time.")
                return
            }
        } else nav.jump(target)
        close()
    }
    component Key: Shortcut {
        context: Qt.ApplicationShortcut
        enabled: panel.shortcutsEnabled && !panel.visible
    }
    Key { sequence: "Ctrl+J"; onActivated: panel.show() }
    Key { sequence: "Ctrl+B"; onActivated: panel.beginEntry(true, -1) }
    Key { sequence: "B"; autoRepeat: false; onActivated: nav.markCurrent() }
    Key { sequence: "Shift+B"; autoRepeat: false; onActivated: nav.remove() }
    Key { sequence: "Shift+P"; onActivated: nav.bookmark(-1) }
    Key { sequence: "Shift+N"; onActivated: nav.bookmark(1) }
    Key { sequence: "Alt+Left"; onActivated: nav.chapter(-1) }
    Key { sequence: "Alt+Right"; onActivated: nav.chapter(1) }
    Key { sequence: ","; onActivated: nav.frame(-1) }
    Key { sequence: "."; onActivated: nav.frame(1) }
    component Action: ItemDelegate {
        height: 32
        width: implicitContentWidth + 20
        padding: 8
        Accessible.name: text
        background: Rectangle {
            radius: 6
            color: parent.down || parent.hovered || parent.visualFocus ? ui.track
                 : parent.highlighted ? ui.field : "transparent"
        }
        contentItem: Text {
            text: parent.text
            textFormat: Text.PlainText
            verticalAlignment: Text.AlignVCenter
            font.pixelSize: 13
            color: parent.highlighted ? panel.accent : ui.text
            elide: Text.ElideRight
        }
    }
    component Field: TextField {
        width: content.width
        height: 34
        color: ui.text; placeholderTextColor: ui.muted
        selectionColor: ui.accent; selectedTextColor: ui.accentInk
        leftPadding: 10
        background: Rectangle {
            color: ui.background; radius: 6
            border.color: parent.activeFocus ? panel.accent : ui.border
        }
        onAccepted: panel.submit()
    }
    component Heading: Text { color: ui.text; font.pixelSize: 13; font.bold: true; topPadding: 6 }
    contentItem: ScrollView {
        id: scroll
        clip: true
        contentWidth: availableWidth
        contentHeight: content.height
        Column {
            id: content
            width: panel.availableWidth
            spacing: 5
            Row {
                Action { text: qsTr("Jump to time"); highlighted: !panel.bookmarking; onClicked: panel.show() }
                Action {
                    text: panel.editing >= 0 ? qsTr("Edit bookmark") : qsTr("Bookmark a time")
                    highlighted: panel.bookmarking
                    onClicked: panel.beginEntry(true, -1)
                }
            }
            Field {
                id: time
                objectName: "navigationTime"
                Accessible.name: panel.bookmarking ? qsTr("Time to bookmark") : qsTr("Time to jump to")
                placeholderText: qsTr("hh:mm:ss, mm:ss, or seconds")
            }
            Field {
                id: label
                visible: panel.bookmarking
                Accessible.name: qsTr("Bookmark label")
                placeholderText: qsTr("Label (optional)")
            }
            Text { id: error; visible: text.length > 0; width: content.width; wrapMode: Text.Wrap; color: ui.dark ? "#ffaaa3" : "#a42319" }
            Item {
                width: content.width; height: 32
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: nav.timestamp(playback.duration); color: ui.muted
                }
                Row {
                    anchors.right: parent.right
                    Action { text: qsTr("Cancel"); onClicked: panel.close() }
                    Action {
                        objectName: "navigationSubmit"
                        text: panel.editing >= 0 ? qsTr("Save") : panel.bookmarking ? qsTr("Bookmark") : qsTr("Jump")
                        highlighted: true
                        onClicked: panel.submit()
                    }
                }
            }
            Heading { text: qsTr("Chapters"); visible: nav.chapters.length > 0 }
            Repeater {
                model: nav.chapters
                Action {
                    required property int index
                    required property var modelData
                    width: content.width
                    text: nav.timestamp(modelData.time) + "   " + modelData.label
                    highlighted: index === nav.chapterAt(playback.position)
                    onClicked: { nav.jump(modelData.time); panel.close() }
                }
            }
            Heading { text: qsTr("Bookmarks") }
            Repeater {
                model: nav.bookmarks
                Row {
                    id: row
                    required property int index
                    required property var modelData
                    Action {
                        width: content.width - edit.width - remove.width
                        text: nav.bookmarkClock(row.modelData.time) + "   " + (row.modelData.label || "")
                        highlighted: row.modelData.time <= playback.position + .1 &&
                            (!nav.bookmarks[row.index + 1] || nav.bookmarks[row.index + 1].time > playback.position + .1)
                        onClicked: { nav.visit(row.index); panel.close() }
                    }
                    Action { id: edit; text: qsTr("Edit"); onClicked: panel.beginEntry(true, row.index) }
                    Action {
                        id: remove; text: qsTr("Remove")
                        onClicked: { nav.remove(row.index); panel.show() }
                    }
                }
            }
            Row {
                Action { text: qsTr("Mark now"); onClicked: { nav.markCurrent(); panel.close() } }
                Action {
                    text: qsTr("Remove all")
                    visible: nav.bookmarks.length > 0
                    onClicked: { nav.removeAll(); panel.show() }
                }
                Action {
                    text: qsTr("Undo")
                    visible: nav.removedCount > 0
                    onClicked: { nav.restore(); panel.show() }
                }
            }
        }
    }
}
