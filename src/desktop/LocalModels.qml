pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

SettingsCard {
    id: card
    required property string modelId
    required property string label
    signal chosen(string modelId)
    signal reveal(Item section)
    readonly property var catalog: transcriptionModels.items
    readonly property var choices: catalog.filter(item => !item.detector)
    readonly property var selected: choices.find(item => item.id === modelId)
    readonly property var detector: catalog.find(item => item.detector)
    property string expanded: ""
    property string pending: ""

    function chooseFile(model) {
        const url = shell.chooseWhisperModel(model.name)
        if (url.toString()) {
            pending = ""
            transcriptionModels.link(model.id, url)
        }
    }
    Component.onCompleted: transcriptionModels.refresh()
    onModelIdChanged: { pending = ""; expanded = "" }
    Connections {
        target: transcriptionModels
        function onChanged() {
            if (transcriptionModels.busy) card.pending = ""
        }
    }

    SettingsText { heading: true; text: qsTr("Local transcription") }
    SettingsText {
        secondary: true
        text: card.selected.ready ? qsTr("Audio and subtitles stay on this computer.")
                                  : qsTr("Choose one Whisper model to generate subtitles offline.")
    }
    SettingsChoice {
        objectName: "defaultTranscriptionModel"
        label: card.label
        enabled: !transcriptionModels.busy
        stacked: width < 370
        height: inputTop + 26
        model: card.choices.map(item => item.name + " · " + (item.ready ? qsTr("Ready") : item.size))
        currentIndex: card.choices.findIndex(item => item.id === card.modelId)
        displayText: card.selected.name + " · " + card.selected.size
        onChosen: index => card.chosen(card.choices[index].id)
    }
    ModelFile { entry: card.selected }
    Rectangle { width: parent.width; height: 1; color: ui.border }
    ModelFile { entry: card.detector }

    component ModelFile: Column {
        id: row
        required property var entry
        readonly property bool confirming: card.pending === entry.id
        readonly property bool removing: entry.managed || !!entry.link
        readonly property bool needsSetup: !entry.ready && (!entry.detector || removing)
        readonly property bool expanded: card.expanded === entry.id
        readonly property bool failed: !!transcriptionModels.error && transcriptionModels.errorId === entry.id
        // A video can be downloading a different Whisper model than the default.
        readonly property bool transferring: transcriptionModels.busy &&
            entry.detector === (transcriptionModels.activeId === card.detector.id)
        width: parent.width
        spacing: 8
        onHeightChanged: if (expanded || confirming || failed) Qt.callLater(() => card.reveal(row))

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
                enabled: row.expanded || row.removing || !transcriptionModels.busy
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
            visible: row.expanded || row.needsSetup
            SettingsText { text: row.entry.detail; secondary: true }
            SettingsText {
                visible: row.removing && (row.entry.detector || !row.entry.ready)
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
                enabled: !row.entry.inUse && !transcriptionModels.busy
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
                        if (row.entry.link) transcriptionModels.remove(row.entry.id)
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
                    enabled: !row.entry.inUse && !transcriptionModels.busy
                    text: row.removing ? qsTr("Remove download") : qsTr("Download")
                    onClicked: {
                        const id = row.entry.id
                        card.pending = ""
                        if (row.removing) transcriptionModels.remove(id)
                        else transcriptionModels.download(id, false)
                    }
                }
            }
        }
        TranscriptionProgress {
            id: transfer
            objectName: "modelTransfer-" + (row.transferring ? transcriptionModels.activeId : row.entry.id)
            visible: row.transferring
            status: transcriptionModels.status
            fraction: transcriptionModels.progress
            onVisibleChanged: if (visible) Qt.callLater(() => card.reveal(transfer))
            onCancelled: transcriptionModels.cancel()
        }
        SettingsText { visible: row.failed; text: transcriptionModels.error }
    }
}
