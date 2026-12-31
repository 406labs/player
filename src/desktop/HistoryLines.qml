import QtQuick
import QtQuick.Controls.Basic

// The lines that were found in a show, below its card.
Column {
    id: found
    // As LineSearch.groups has them, or null.
    required property var lines
    readonly property var rows: lines?.lines ?? []
    readonly property bool wide: width >= 600
    signal chosen(string path, real time)
    signal moreRequested()
    signal createRequested(var files)
    function clock(t) {
        const n = Math.floor(t), m = Math.floor(n / 60)
        return (m >= 60 ? Math.floor(m / 60) + ":" + (m % 60).toString().padStart(2, "0") : m) + ":" + (n % 60).toString().padStart(2, "0")
    }
    function focusRow(index) { list.itemAt(index)?.takeFocus() }
    visible: rows.length > 0
    spacing: 2; topPadding: 1; bottomPadding: 12
    Rectangle { y: 0; width: parent.width; height: 1; color: ui.border }
    Item { width: 1; height: 3 }
    Repeater {
        id: list
        model: found.rows.length
        Column {
            id: entry
            required property int index
            readonly property var row: found.rows[index] ?? ({})
            function takeFocus() { words.forceActiveFocus(Qt.TabFocusReason) }
            x: 10; width: found.width - 20
            SettingsText {
                visible: !found.wide && !!entry.row.first
                x: 10; width: parent.width - 20; topPadding: 6; bottomPadding: 2
                text: entry.row.title ?? ""; font.weight: Font.DemiBold; wrapMode: Text.NoWrap; elide: Text.ElideRight
            }
            LineRow {
                id: words
                objectName: "historyLine"
                width: parent.width
                indent: found.wide ? Math.min(220, width * .27) : 0
                ground: "transparent"
                heading: entry.row.first ? entry.row.title : ""
                line: entry.row.line ?? ""; spoken: entry.row.spoken ?? ""
                timestamp: found.clock(entry.row.time ?? 0); place: entry.row.code ?? ""
                current: false
                enabled: !found.lines?.away
                onClicked: found.chosen(entry.row.path, entry.row.time)
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                Keys.onDownPressed: found.focusRow(entry.index + 1)
                Keys.onUpPressed: found.focusRow(entry.index - 1)
            }
        }
    }
    SyncButton {
        objectName: "historyMoreLines"
        x: 20; visible: !!found.lines?.more
        text: qsTr("Show %1 more").arg(found.lines?.more ?? 0)
        Accessible.description: found.lines?.folder.split("/").pop() ?? ""
        onClicked: {
            const next = found.rows.length
            found.moreRequested()
            if (activeFocus) Qt.callLater(found.focusRow, next)
        }
    }
    Item {
        visible: !!found.lines?.wordlessNote
        width: parent.width; height: note.height + 16
        SettingsText {
            id: note
            x: 20; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 60 - create.width
            text: found.lines?.wordlessNote ?? ""; secondary: true; font.pixelSize: 12
        }
        SyncButton {
            id: create
            anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
            symbol: "cc"; text: qsTr("Create subtitles…")
            onClicked: found.createRequested(found.lines.wordless)
        }
    }
}
