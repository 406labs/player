pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// Every model on this computer in one list: what it's for, whether anything
// uses it, how big it is and a way to delete it.
PanelPopup {
    id: panel
    readonly property var models: {
        const found = []
        for (const manager of [transcriptionModels, translationModels, languageModels])
            for (const entry of manager.items) if (entry.managed || entry.link) found.push({manager: manager, entry: entry})
        return found
    }
    // Files the user keeps somewhere else aren't Player's storage.
    readonly property real total: sum(models.filter(item => item.entry.housed))
    readonly property real elsewhere: sum(models.filter(item => !item.entry.housed))
    property string pending: ""
    function sum(items) { return items.reduce((bytes, item) => bytes + item.entry.stored, 0) }
    function size(bytes) { return Qt.locale().formattedDataSize(bytes, 1, Locale.DataSizeSIFormat) }

    modal: true
    focus: true
    anchors.centerIn: parent
    padding: width < 390 ? 12 : 20
    width: parent ? Math.min(parent.width - 20, 560) : 0
    height: parent ? Math.min(parent.height - 20, list.y + rows.height + 2 * padding) : 0
    background: Rectangle { color: ui.background; border.color: ui.track; radius: 12 }
    onAboutToShow: {
        pending = ""
        list.contentY = 0
        transcriptionModels.refresh()
        translationModels.refresh()
        languageModels.refresh()
    }

    contentItem: Item {
        SettingsText {
            id: heading
            title: true; text: qsTr("Models on this computer")
            width: parent.width - done.width - 8
        }
        CloseButton {
            id: done
            objectName: "closeModelStorage"
            anchors { right: parent.right; top: parent.top; topMargin: -2 }
            onClicked: panel.close()
        }
        SettingsText {
            id: summary
            objectName: "modelStorageSummary"
            anchors { top: heading.bottom; topMargin: 8 }
            secondary: true
            text: !panel.models.length ? qsTr("No models yet. Player asks before it downloads one.")
                : panel.elsewhere > 0 ? qsTr("%1 in Player’s folder, and %2 in files you keep somewhere else.").arg(panel.size(panel.total)).arg(panel.size(panel.elsewhere))
                : qsTr("%1 in total.").arg(panel.size(panel.total))
        }
        Flickable {
            id: list
            y: summary.y + summary.height + 14
            width: parent.width; height: parent.height - y
            contentWidth: width; contentHeight: rows.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                id: scrollbar
                policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
            readonly property Item focused: Window.activeFocusItem
            onFocusedChanged: Qt.callLater(revealFocus)
            function revealFocus() {
                if (!focused || !focused.visualFocus || !panel.opened) return
                let current = focused
                while (current && current !== rows) current = current.parent
                if (current) reveal(focused)
            }
            function reveal(item) {
                const y = item.mapToItem(rows, 0, 0).y
                if (y < contentY) contentY = Math.max(0, y - 8)
                else if (y + item.height > contentY + height)
                    contentY = Math.max(0, Math.min(contentHeight - height, y + item.height + 8 - height))
            }
            Column {
                id: rows
                objectName: "modelStorageRows"
                width: list.width - (scrollbar.policy === ScrollBar.AlwaysOn ? 14 : 0)
                Repeater {
                    // A count keeps the rows, and the focus, when a model changes.
                    model: panel.models.length
                    Column {
                        id: row
                        required property int index
                        readonly property var manager: panel.models[index]?.manager ?? transcriptionModels
                        readonly property var entry: panel.models[index]?.entry ?? ({})
                        readonly property bool confirming: !!entry.id && panel.pending === entry.id
                        readonly property bool locked: !!entry.inUse || manager.busy
                        width: rows.width
                        topPadding: 12; bottomPadding: 12; spacing: 8
                        onConfirmingChanged: if (confirming) Qt.callLater(() => list.reveal(row))
                        Rectangle { y: 0; width: parent.width; height: 1; color: ui.border }
                        Item {
                            width: parent.width
                            height: Math.max(about.height, action.height)
                            Column {
                                id: about
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - action.width - size.width - 24; spacing: 3
                                SettingsText { heading: true; text: row.entry.name || "" }
                                SettingsText {
                                    objectName: "modelPurpose-" + row.entry.id
                                    secondary: true
                                    text: row.manager === translationModels ? qsTr("Translation") : row.manager === languageModels ? qsTr("Language detection")
                                        : row.entry.detector ? qsTr("Extra pass for missed dialogue") : qsTr("Transcription")
                                }
                                Row {
                                    spacing: 6
                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 7; height: 7; radius: 4
                                        color: row.entry.used || row.entry.inUse ? ui.accent : "transparent"
                                        border.color: row.entry.used || row.entry.inUse ? ui.accent : ui.muted
                                    }
                                    SettingsText {
                                        objectName: "modelUse-" + row.entry.id
                                        width: Math.min(implicitWidth, about.width - 13)
                                        secondary: !row.entry.used && !row.entry.inUse
                                        text: row.entry.use || ""
                                    }
                                }
                            }
                            SettingsText {
                                id: size
                                anchors { right: action.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                                width: implicitWidth
                                text: row.entry.storedSize || qsTr("Missing")
                            }
                            SettingsButton {
                                id: action
                                objectName: "eraseModel-" + row.entry.id
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                width: 74; height: 25
                                enabled: !row.locked && !row.confirming
                                text: row.entry.erasable ? qsTr("Delete…") : qsTr("Unlink")
                                Accessible.name: (row.entry.erasable ? qsTr("Delete %1") : qsTr("Unlink %1")).arg(row.entry.name || "")
                                onClicked: {
                                    if (row.entry.erasable) panel.pending = row.entry.id
                                    else { panel.pending = ""; row.manager.remove(row.entry.id) }
                                }
                            }
                        }
                        SettingsText {
                            visible: !!row.entry.link && (!row.entry.erasable || row.confirming)
                            secondary: true; wrapMode: Text.NoWrap; elide: Text.ElideMiddle
                            text: (row.entry.variant ? qsTr("Your file, not the version Player downloads: %1") : qsTr("Your file: %1")).arg(row.entry.link || "")
                            ToolTip.text: row.entry.link || ""; ToolTip.delay: 350; ToolTip.visible: pathHover.hovered
                            HoverHandler { id: pathHover }
                        }
                        SettingsText {
                            objectName: "eraseConsent-" + row.entry.id
                            visible: row.confirming
                            text: {
                                const question = qsTr("Delete %1 and free %2?").arg(row.entry.name || "").arg(row.entry.storedSize || "")
                                const after = row.entry.variant ? qsTr("It isn’t the file Player downloads, so you can’t get it back from Player.")
                                    : row.entry.successor ? qsTr("You can’t download it again, because %1 replaced it.").arg(row.entry.successor)
                                    : qsTr("You can download it again later.")
                                return [question, row.entry.used ? qsTr("Player uses this model.") : "", after].filter(Boolean).join(" ")
                            }
                        }
                        Row {
                            visible: row.confirming; spacing: 6
                            SettingsButton { height: 25; text: qsTr("Cancel"); onClicked: panel.pending = "" }
                            SettingsButton {
                                objectName: "unlinkModel-" + row.entry.id
                                visible: !!row.entry.link
                                height: 25; enabled: !row.locked
                                text: qsTr("Unlink and keep the file")
                                onClicked: { panel.pending = ""; row.manager.remove(row.entry.id) }
                            }
                            SettingsButton {
                                objectName: "confirmErase-" + row.entry.id
                                height: 25; primary: true; enabled: !row.locked
                                text: qsTr("Delete")
                                onClicked: { panel.pending = ""; row.manager.erase(row.entry.id) }
                            }
                        }
                        SettingsText {
                            visible: !!text && row.manager.errorId === row.entry.id
                            text: row.manager.error
                        }
                    }
                }
            }
        }
    }
}
