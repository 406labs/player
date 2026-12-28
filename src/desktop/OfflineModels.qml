pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// The models that create subtitles, and the files they use.
SettingsCard {
    id: card
    readonly property var detector: transcriptionModels.items.find(item => item.detector)
    property string pending: ""
    signal reveal(Item section)

    Component.onCompleted: { transcriptionModels.refresh(); translationModels.refresh(); languageModels.refresh() }
    Connections {
        target: transcriptionModels
        function onChanged() { if (transcriptionModels.busy) card.pending = "" }
    }
    Connections {
        target: translationModels
        function onChanged() { if (translationModels.busy) card.pending = "" }
    }
    Connections {
        target: languageModels
        function onChanged() { if (languageModels.busy) card.pending = "" }
    }

    spacing: 16
    Column {
        width: parent.width; spacing: 4
        SettingsText { title: true; font.pixelSize: 15; text: qsTr("Offline models") }
        SettingsText { secondary: true; text: qsTr("Create subtitles on this computer. Audio and subtitles never leave it.") }
    }
    Rectangle { width: parent.width; height: 1; color: ui.border }
    // One group per job, all in the same order: what it does, which model, its state.
    Group {
        name: qsTr("Transcription")
        about: qsTr("Turns the dialogue in a video into subtitles.")
        Choice { objectName: "speechModels"; manager: transcriptionModels }
        Column {
            width: parent.width; spacing: 4
            SettingsCheck {
                objectName: "extraPass"
                text: qsTr("Extra pass for missed dialogue")
                checked: transcriptionModels.extraPass
                onToggled: transcriptionModels.extraPass = checked
            }
            SettingsText {
                leftPadding: 19; secondary: true
                text: qsTr("Takes about twice as long and may change nothing.")
            }
        }
        // Its small file only needs attention while it's missing.
        Loader {
            x: 19; width: parent.width - x
            active: transcriptionModels.extraPass && (!card.detector.ready || transcriptionModels.activeId === card.detector.id)
            visible: active
            sourceComponent: ModelFile { manager: transcriptionModels; entry: card.detector }
        }
    }
    Rectangle { width: parent.width; height: 1; color: ui.border }
    Group {
        name: qsTr("Translation")
        about: qsTr("Translates subtitles into another language. Quality varies by language.")
        Choice { objectName: "translationModels"; manager: translationModels }
    }
    Rectangle { width: parent.width; height: 1; color: ui.border }
    Group {
        name: qsTr("Language detection")
        about: qsTr("Finds out which language subtitles are in when they have no label, asks when the label looks wrong, and leaves scenes alone that are already in the language you want.")
        Choice { objectName: "languageModels"; manager: languageModels }
    }
    Rectangle { width: parent.width; height: 1; color: ui.border }
    Item {
        width: parent.width; height: Math.max(usage.height, manageAll.height)
        SettingsText {
            id: usage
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
            height: 25; text: qsTr("Manage models…")
            onClicked: { card.pending = ""; storage.open() }
        }
    }
    ModelStorage {
        id: storage
        objectName: "modelStorage"
        parent: Overlay.overlay
    }

    component Group: Column {
        id: group
        required property string name
        required property string about
        default property alias contents: fields.data
        width: parent.width; spacing: 10
        Column {
            width: parent.width; spacing: 3
            SettingsText { heading: true; text: group.name }
            SettingsText { secondary: true; text: group.about }
        }
        Column { id: fields; width: parent.width; spacing: 12 }
    }

    component Choice: Column {
        id: section
        required property var manager
        readonly property var choices: manager.items.filter(item => !item.detector)
        readonly property var selected: choices.find(item => item.id === manager.preferred) || choices[0]
        width: parent.width
        spacing: 8
        SettingsChoice {
            id: picker
            objectName: section.objectName + "Choice"
            visible: section.choices.length > 1
            label: qsTr("Model")
            enabled: !section.manager.busy
            height: 26
            model: section.choices.map(item => [item.role, item.name, item.ready ? qsTr("Ready") : item.size].filter(Boolean).join(" · "))
            currentIndex: section.choices.findIndex(item => item.id === section.selected.id)
            displayText: section.selected.name
            onChosen: index => {
                card.pending = ""
                section.manager.preferred = section.choices[index].id
            }
        }
        Row {
            visible: !picker.visible
            width: parent.width; spacing: 8
            SettingsText { id: only; width: implicitWidth; text: qsTr("Model") }
            SettingsText { width: parent.width - only.width - 8; text: section.selected.name }
        }
        ModelFile {
            // Under the model's name.
            x: picker.implicitLabelWidth + 8; width: parent.width - x
            manager: section.manager; entry: section.selected
        }
    }

    component ModelFile: Column {
        id: row
        required property var manager
        required property var entry
        readonly property bool speech: manager === transcriptionModels
        readonly property bool confirming: card.pending === entry.id
        readonly property bool upgradable: !!entry.update.name && !entry.inUse && !transferring
        readonly property bool upgrading: upgradable && card.pending === "update-" + entry.id
        readonly property bool removing: entry.managed || !!entry.link
        readonly property bool failed: !!row.manager.error && row.manager.errorId === entry.id
        // A video can be downloading a different Whisper model than the default.
        readonly property bool transferring: row.manager.busy &&
            (!speech || entry.detector === (row.manager.activeId === card.detector.id))
        function chooseFile() {
            const url = shell.chooseLocalModel(entry.name, entry.suffix)
            if (!url.toString()) return
            card.pending = ""
            manager.link(entry.id, url)
        }
        width: parent.width
        spacing: 8
        onHeightChanged: if (confirming || upgrading || failed) Qt.callLater(() => card.reveal(row))

        SettingsText {
            objectName: "modelReady-" + row.entry.id
            visible: row.entry.ready
            leftPadding: 20
            text: [row.entry.availability, row.entry.size, row.entry.inUse ? qsTr("In use") : ""].filter(Boolean).join(" · ")
            Glyph { symbol: "tick"; ink: ui.text; width: 16; height: 16 }
        }
        SettingsText {
            visible: row.entry.ready && row.speech && !row.entry.detector
            secondary: true; text: row.entry.detail
        }
        Column {
            width: parent.width; spacing: 8
            visible: row.upgradable
            SettingsText { text: qsTr("%1 replaces this model.").arg(row.entry.update.name || ""); }
            SettingsText {
                objectName: "modelUpdateConsent-" + row.entry.id
                secondary: true
                text: !row.upgrading ? row.entry.update.detail || ""
                    : (row.entry.link ? qsTr("Download %1 from %3 (%2)? Your linked file stays where it is.")
                                      : qsTr("Download %1 from %3 (%2)? Player then removes its copy of the old model."))
                        .arg(row.entry.update.name).arg(row.entry.update.size).arg(row.entry.host)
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
            visible: !row.entry.ready
            SettingsText {
                readonly property string status: row.removing || !!row.entry.candidate.toString() ? row.entry.availability
                    : qsTr("Not downloaded · %1").arg(row.entry.size)
                text: row.entry.detector ? qsTr("Needs %1 · %2").arg(row.entry.name).arg(status) : status
            }
            SettingsText {
                visible: row.speech && !row.entry.detector
                secondary: true; text: row.entry.detail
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
                                    : qsTr("Download %1 from %3 (%2)?").arg(row.entry.name).arg(row.entry.size).arg(row.entry.host)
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
