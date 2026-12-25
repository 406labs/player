pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// The models that create subtitles, and the files they use.
SettingsCard {
    id: card
    readonly property var detector: transcriptionModels.items.find(item => item.detector)
    property string expanded: ""
    property string pending: ""
    signal reveal(Item section)

    Component.onCompleted: { transcriptionModels.refresh(); translationModels.refresh() }
    Connections {
        target: transcriptionModels
        function onChanged() { if (transcriptionModels.busy) card.pending = "" }
    }
    Connections {
        target: translationModels
        function onChanged() { if (translationModels.busy) card.pending = "" }
    }

    SettingsText { heading: true; text: qsTr("Offline models") }
    SettingsText {
        secondary: true
        text: qsTr("Used to create subtitles. Audio and subtitles stay on this computer.")
    }
    Choice {
        objectName: "speechModels"
        manager: transcriptionModels
        label: qsTr("Speech recognition")
    }
    Rectangle { width: parent.width; height: 1; color: ui.border }
    SettingsCheck {
        objectName: "extraPass"
        text: qsTr("Extra pass for missed dialogue")
        checked: transcriptionModels.extraPass
        onToggled: transcriptionModels.extraPass = checked
    }
    SettingsText {
        secondary: true
        text: qsTr("Listens a second time for lines the first pass missed. Takes about twice as long and may change nothing.")
    }
    Loader {
        width: parent.width
        active: transcriptionModels.extraPass || card.detector.managed || !!card.detector.link || !!card.detector.candidate.toString()
        visible: active
        sourceComponent: ModelFile { manager: transcriptionModels; entry: card.detector }
    }
    Rectangle { width: parent.width; height: 1; color: ui.border }
    Choice {
        objectName: "translationModels"
        manager: translationModels
        label: qsTr("Translation")
    }
    Rectangle { width: parent.width; height: 1; color: ui.border }
    Item {
        width: parent.width; height: Math.max(total.height, manageAll.height)
        SettingsText {
            id: total
            objectName: "modelStorageTotal"
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - (manageAll.visible ? manageAll.width + 10 : 0)
            heading: true
            text: qsTr("Total model storage · %1").arg(storage.total > 0 ? storage.size(storage.total) : qsTr("None"))
        }
        SettingsButton {
            id: manageAll
            objectName: "manageModels"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            visible: storage.models.length > 0
            height: 25; text: qsTr("Manage all…")
            Accessible.name: qsTr("Manage all models")
            onClicked: { card.pending = ""; storage.open() }
        }
    }
    ModelStorage {
        id: storage
        objectName: "modelStorage"
        parent: Overlay.overlay
    }

    component Choice: Column {
        id: section
        required property var manager
        required property string label
        readonly property var choices: manager.items.filter(item => !item.detector)
        readonly property var selected: choices.find(item => item.id === manager.preferred) || choices[0]
        width: parent.width
        spacing: 8
        SettingsChoice {
            objectName: section.objectName + "Choice"
            visible: section.choices.length > 1
            label: section.label
            enabled: !section.manager.busy
            stacked: width < 370
            height: inputTop + 26
            model: section.choices.map(item => [item.role, item.name, item.ready ? qsTr("Ready") : item.size].filter(Boolean).join(" · "))
            currentIndex: section.choices.findIndex(item => item.id === section.selected.id)
            displayText: section.selected.name + " · " + section.selected.size
            onChosen: index => {
                card.pending = card.expanded = ""
                section.manager.preferred = section.choices[index].id
            }
        }
        SettingsText {
            visible: section.choices.length === 1
            text: section.label + " · " + section.selected.name + " · " + section.selected.size
        }
        ModelFile { manager: section.manager; entry: section.selected }
    }

    component ModelFile: Column {
        id: row
        required property var manager
        required property var entry
        readonly property bool translation: manager === translationModels
        readonly property bool confirming: card.pending === entry.id
        readonly property bool upgradable: !!entry.update.name && !entry.inUse && !transferring
        readonly property bool upgrading: upgradable && card.pending === "update-" + entry.id
        readonly property bool removing: entry.managed || !!entry.link
        readonly property bool needsSetup: !entry.ready
        readonly property bool expanded: card.expanded === entry.id
        readonly property bool failed: !!row.manager.error && row.manager.errorId === entry.id
        // A video can be downloading a different Whisper model than the default.
        readonly property bool transferring: row.manager.busy &&
            (translation || entry.detector === (row.manager.activeId === card.detector.id))
        function chooseFile() {
            const url = shell.chooseLocalModel(entry.name, translation)
            if (!url.toString()) return
            card.pending = ""
            manager.link(entry.id, url)
        }
        width: parent.width
        spacing: 8
        onHeightChanged: if (expanded || confirming || upgrading || failed) Qt.callLater(() => card.reveal(row))

        Item {
            width: parent.width
            visible: row.entry.ready
            height: Math.max(summary.height, more.height)
            Column {
                id: summary
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - (more.visible ? more.width + 10 : 0)
                spacing: 4
                SettingsText {
                    leftPadding: 20
                    text: {
                        const status = row.entry.detector ? qsTr("%1 · Ready").arg(row.entry.name) : row.entry.availability
                        return row.entry.inUse ? qsTr("%1 · In use").arg(status) : status
                    }
                    Glyph {
                        symbol: "tick"; ink: ui.text; width: 16; height: 16
                    }
                }
            }
            SettingsButton {
                id: more
                objectName: "modelDetails-" + row.entry.id
                visible: !row.needsSetup
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                height: 25
                text: row.expanded ? qsTr("Hide") : qsTr("Manage…")
                Accessible.name: row.expanded ? qsTr("Hide details for %1").arg(row.entry.name)
                                              : qsTr("Manage %1").arg(row.entry.name)
                Accessible.description: row.expanded ? qsTr("File details expanded") : qsTr("File details collapsed")
                onClicked: {
                    card.pending = ""
                    card.expanded = row.expanded ? "" : row.entry.id
                }
            }
        }
        Column {
            width: parent.width; spacing: 8
            visible: row.upgradable
            SettingsText { text: qsTr("%1 replaces this model.").arg(row.entry.update.name || ""); }
            SettingsText {
                objectName: "modelUpdateConsent-" + row.entry.id
                secondary: true
                text: !row.upgrading ? row.entry.update.detail || ""
                    : (row.entry.link ? qsTr("Download %1 from Hugging Face (%2)? Your linked file stays where it is.")
                                      : qsTr("Download %1 from Hugging Face (%2)? Player then removes its copy of the old model."))
                        .arg(row.entry.update.name).arg(row.entry.update.size)
            }
            Flow {
                width: parent.width; spacing: 6
                SettingsButton { visible: row.upgrading; height: 25; text: qsTr("Cancel"); onClicked: card.pending = "" }
                SettingsButton {
                    objectName: "updateModel-" + row.entry.id
                    height: 25; primary: row.upgrading
                    enabled: !row.manager.busy
                    text: row.upgrading ? qsTr("Download and replace") : qsTr("Update… (%1)").arg(row.entry.update.size || "")
                    onClicked: {
                        if (!row.upgrading) { card.pending = "update-" + row.entry.id; return }
                        card.pending = ""
                        row.manager.update(row.entry.id)
                    }
                }
            }
        }
        Column {
            width: parent.width; spacing: 8
            visible: row.expanded || row.needsSetup
            SettingsText {
                text: row.entry.detector ? qsTr("Needs %1 (%2).").arg(row.entry.name).arg(row.entry.size) : row.entry.detail
                visible: !row.entry.detector || !row.entry.ready
                secondary: true
            }
            SettingsText {
                visible: !!row.entry.candidate.toString() || (row.removing && (row.entry.detector || !row.entry.ready))
                text: row.entry.availability
            }
            SettingsText {
                visible: !!text
                text: row.entry.link
                wrapMode: Text.NoWrap; elide: Text.ElideMiddle
                secondary: true
                ToolTip.text: text; ToolTip.delay: 350; ToolTip.visible: pathHover.hovered
                HoverHandler { id: pathHover }
            }
            Flow {
                width: parent.width; spacing: 6
                visible: !row.confirming && !row.transferring
                enabled: !row.entry.inUse && !row.manager.busy
                SettingsButton {
                    objectName: "foundModel-" + row.entry.id
                    visible: !!row.entry.candidate.toString()
                    height: 25; text: qsTr("Verify and use")
                    onClicked: row.manager.link(row.entry.id, row.entry.candidate)
                }
                SettingsButton {
                    objectName: "downloadModel-" + row.entry.id
                    visible: !row.removing
                    height: 25; text: qsTr("Download…")
                    onClicked: card.pending = row.entry.id
                }
                SettingsButton {
                    objectName: "linkModel-" + row.entry.id
                    visible: !row.entry.managed
                    height: 25; text: row.entry.link ? qsTr("Link another file…") : qsTr("Already downloaded?")
                    onClicked: row.chooseFile()
                }
                SettingsButton {
                    objectName: "removeModel-" + row.entry.id
                    visible: row.removing
                    height: 25; text: row.entry.link ? qsTr("Unlink") : qsTr("Remove…")
                    onClicked: {
                        if (row.entry.link) row.manager.remove(row.entry.id)
                        else card.pending = row.entry.id
                    }
                }
            }
            SettingsText {
                objectName: "modelConsent-" + row.entry.id
                visible: row.confirming
                text: row.removing ? qsTr("Remove Player’s download of %1?").arg(row.entry.name)
                                    : qsTr("Download %1 from Hugging Face (%2)?").arg(row.entry.name).arg(row.entry.size)
            }
            Flow {
                width: parent.width; spacing: 6; visible: row.confirming
                SettingsButton { height: 25; text: qsTr("Cancel"); onClicked: card.pending = "" }
                SettingsButton {
                    height: 25; primary: true
                    enabled: !row.entry.inUse && !row.manager.busy
                    text: row.removing ? qsTr("Remove download") : qsTr("Download")
                    onClicked: {
                        const id = row.entry.id
                        card.pending = ""
                        if (row.removing) row.manager.remove(id)
                        else row.manager.download(id, false)
                    }
                }
            }
        }
        TranscriptionProgress {
            id: transfer
            objectName: "modelTransfer-" + (row.transferring ? row.manager.activeId : row.entry.id)
            visible: row.transferring
            status: row.manager.status
            fraction: row.manager.progress
            onVisibleChanged: if (visible) Qt.callLater(() => card.reveal(transfer))
            onCancelled: row.manager.cancel()
        }
        SettingsText { visible: row.failed; text: row.manager.error }
    }
}
