pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

SettingsCard {
    id: card
    required property string modelId
    required property string label
    property bool translation: false
    readonly property var manager: translation ? translationModels : transcriptionModels
    signal chosen(string modelId)
    signal reveal(Item section)
    readonly property var catalog: card.manager.items
    readonly property var choices: catalog.filter(item => !item.detector)
    readonly property var selected: choices.find(item => item.id === modelId) || choices[0]
    readonly property var detector: catalog.find(item => item.detector)
    property string expanded: ""
    property string pending: ""

    function chooseFile(model) {
        const url = shell.chooseLocalModel(model.name, card.translation)
        if (url.toString()) {
            pending = ""
            card.manager.link(model.id, url)
        }
    }
    Component.onCompleted: card.manager.refresh()
    onModelIdChanged: { pending = ""; expanded = "" }
    Connections {
        target: card.manager
        function onChanged() {
            if (card.manager.busy) card.pending = ""
        }
    }

    SettingsText { heading: true; text: card.translation ? qsTr("Local translation") : qsTr("Local transcription") }
    SettingsText {
        secondary: true
        text: card.translation ? card.selected.name + " · " + card.selected.size
            : card.selected.ready ? qsTr("Audio and subtitles stay on this computer.")
                                  : qsTr("Choose one Whisper model to generate subtitles offline.")
    }
    SettingsChoice {
        objectName: card.translation ? "" : "defaultTranscriptionModel"
        visible: card.choices.length > 1
        label: card.label
        enabled: !card.manager.busy
        stacked: width < 370
        height: inputTop + 26
        model: card.choices.map(item => [item.role, item.name, item.ready ? qsTr("Ready") : item.size].filter(Boolean).join(" · "))
        currentIndex: card.choices.findIndex(item => item.id === card.modelId)
        displayText: card.selected.name + " · " + card.selected.size
        onChosen: index => card.chosen(card.choices[index].id)
    }
    ModelFile { entry: card.selected }
    Rectangle { visible: !card.translation; width: parent.width; height: 1; color: ui.border }
    Loader {
        width: parent.width; visible: active; active: !card.translation
        sourceComponent: ModelFile { entry: card.detector }
    }

    component ModelFile: Column {
        id: row
        required property var entry
        readonly property bool confirming: card.pending === entry.id
        readonly property bool upgradable: !!entry.update.name && !entry.inUse && !transferring
        readonly property bool upgrading: upgradable && card.pending === "update-" + entry.id
        readonly property bool removing: entry.managed || !!entry.link
        readonly property bool needsSetup: !entry.ready && (!entry.detector || removing)
        readonly property bool expanded: card.expanded === entry.id
        readonly property bool failed: !!card.manager.error && card.manager.errorId === entry.id
        // A video can be downloading a different Whisper model than the default.
        readonly property bool transferring: card.manager.busy &&
            (card.translation || entry.detector === (card.manager.activeId === card.detector.id))
        width: parent.width
        spacing: 8
        onHeightChanged: if (expanded || confirming || upgrading || failed) Qt.callLater(() => card.reveal(row))

        Item {
            width: parent.width
            visible: row.entry.detector || row.entry.ready
            height: Math.max(summary.height, more.height)
            Column {
                id: summary
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - (more.visible ? more.width + 10 : 0)
                spacing: 4
                SettingsText { visible: row.entry.detector; heading: true; text: qsTr("Enhanced mode") }
                SettingsText {
                    leftPadding: row.entry.ready ? 20 : 0
                    secondary: !row.entry.ready
                    text: {
                        let status = row.entry.availability
                        if (row.entry.detector) {
                            status = row.entry.ready ? qsTr("%1 · Ready").arg(row.entry.name)
                                                     : qsTr("Optional · %1 · %2").arg(row.entry.name).arg(row.entry.size)
                        }
                        return row.entry.inUse ? qsTr("%1 · In use").arg(status) : status
                    }
                    Glyph {
                        visible: row.entry.ready
                        symbol: "tick"; ink: ui.text; width: 16; height: 16
                    }
                }
            }
            SettingsButton {
                id: more
                objectName: "modelDetails-" + row.entry.id
                visible: !row.needsSetup
                enabled: row.expanded || row.removing || !card.manager.busy
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                height: 25
                text: row.expanded ? qsTr("Hide") : row.removing ? qsTr("Manage…") : qsTr("Set up…")
                Accessible.name: row.expanded ? qsTr("Hide details for %1").arg(row.entry.name)
                               : row.removing ? qsTr("Manage %1").arg(row.entry.name) : qsTr("Set up Enhanced mode")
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
                    enabled: !card.manager.busy
                    text: row.upgrading ? qsTr("Download and replace") : qsTr("Update… (%1)").arg(row.entry.update.size || "")
                    onClicked: {
                        if (!row.upgrading) { card.pending = "update-" + row.entry.id; return }
                        card.pending = ""
                        card.manager.update(row.entry.id)
                    }
                }
            }
        }
        Column {
            width: parent.width; spacing: 8
            visible: row.expanded || row.needsSetup
            SettingsText { text: row.entry.detail; secondary: true }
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
                enabled: !row.entry.inUse && !card.manager.busy
                SettingsButton {
                    objectName: "foundModel-" + row.entry.id
                    visible: !!row.entry.candidate.toString()
                    height: 25; text: qsTr("Verify and use")
                    onClicked: card.manager.link(row.entry.id, row.entry.candidate)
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
                    onClicked: card.chooseFile(row.entry)
                }
                SettingsButton {
                    objectName: "removeModel-" + row.entry.id
                    visible: row.removing
                    height: 25; text: row.entry.link ? qsTr("Unlink") : qsTr("Remove…")
                    onClicked: {
                        if (row.entry.link) card.manager.remove(row.entry.id)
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
                    enabled: !row.entry.inUse && !card.manager.busy
                    text: row.removing ? qsTr("Remove download") : qsTr("Download")
                    onClicked: {
                        const id = row.entry.id
                        card.pending = ""
                        if (row.removing) card.manager.remove(id)
                        else card.manager.download(id, false)
                    }
                }
            }
        }
        TranscriptionProgress {
            id: transfer
            objectName: "modelTransfer-" + (row.transferring ? card.manager.activeId : row.entry.id)
            visible: row.transferring
            status: card.manager.status
            fraction: card.manager.progress
            onVisibleChanged: if (visible) Qt.callLater(() => card.reveal(transfer))
            onCancelled: card.manager.cancel()
        }
        SettingsText { visible: row.failed; text: card.manager.error }
    }
}
