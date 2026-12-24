import QtQuick
import QtQuick.Controls.Basic

SettingsCard {
    id: card
    property string pending: ""
    readonly property var choices: transcriptionModels.items.filter(item => !item.detector)
    function chooseFile(model) {
        const url = shell.chooseWhisperModel(model.name)
        if (url.toString()) {
            pending = ""
            transcriptionModels.link(model.id, url)
        }
    }
    Component.onCompleted: transcriptionModels.refresh()
    SettingsText { heading: true; text: qsTr("Local transcription") }
    SettingsText {
        secondary: true
        text: qsTr("Generate subtitles in the spoken language. Audio and text stay on this computer. Download a model or link a multilingual whisper.cpp file.")
    }
    SettingsChoice {
        objectName: "defaultTranscriptionModel"
        label: qsTr("Default model")
        height: 26
        model: card.choices.map(item => item.name)
        currentIndex: card.choices.findIndex(item => item.id === transcriptionModels.preferred)
        onChosen: index => transcriptionModels.preferred = card.choices[index].id
    }
    Repeater {
        model: transcriptionModels.items
        delegate: Column {
            id: row
            required property var modelData
            readonly property bool confirming: card.pending === modelData.id
            readonly property bool removing: modelData.managed || !!modelData.link
            width: parent.width
            spacing: 6
            Rectangle { width: parent.width; height: 1; color: ui.border }
            Item { width: 1; height: 1 }
            SettingsText {
                heading: true
                text: row.modelData.name + "  ·  " + row.modelData.size
            }
            SettingsText { text: row.modelData.detail; secondary: true }
            SettingsText {
                text: row.modelData.inUse ? qsTr("%1 · In use").arg(row.modelData.availability) : row.modelData.availability
                color: row.modelData.ready ? ui.accent : ui.text
            }
            SettingsText {
                visible: !!text
                text: row.modelData.link
                textFormat: Text.PlainText
                elide: Text.ElideMiddle; maximumLineCount: 1
                secondary: true
                ToolTip.text: text; ToolTip.delay: 350; ToolTip.visible: pathHover.hovered
                HoverHandler { id: pathHover }
            }
            Flow {
                width: parent.width; spacing: 6
                visible: !row.confirming
                enabled: !row.modelData.inUse && !transcriptionModels.busy
                SettingsButton {
                    objectName: "downloadModel-" + row.modelData.id
                    visible: !row.removing
                    height: 25; text: qsTr("Download…")
                    onClicked: card.pending = row.modelData.id
                }
                SettingsButton {
                    objectName: "linkModel-" + row.modelData.id
                    visible: !row.modelData.managed
                    height: 25; text: row.modelData.link ? qsTr("Link another file…") : qsTr("Already downloaded?")
                    onClicked: card.chooseFile(row.modelData)
                }
                SettingsButton {
                    visible: row.removing
                    height: 25; text: row.modelData.link ? qsTr("Unlink") : qsTr("Remove…")
                    onClicked: {
                        if (row.modelData.link) transcriptionModels.remove(row.modelData.id)
                        else card.pending = row.modelData.id
                    }
                }
            }
            SettingsText {
                visible: row.confirming
                text: row.removing ? qsTr("Remove Player’s download of %1?").arg(row.modelData.name)
                                    : qsTr("Download %1 from Hugging Face (%2)?").arg(row.modelData.name).arg(row.modelData.size)
            }
            Flow {
                width: parent.width; spacing: 6; visible: row.confirming
                SettingsButton { height: 25; text: qsTr("Cancel"); onClicked: card.pending = "" }
                SettingsButton {
                    height: 25; primary: true
                    text: row.removing ? qsTr("Remove download") : qsTr("Download")
                    onClicked: {
                        const id = row.modelData.id
                        card.pending = ""
                        if (row.removing) transcriptionModels.remove(id)
                        else transcriptionModels.download(id, false)
                    }
                }
            }
            TranscriptionProgress {
                objectName: "modelTransfer-" + row.modelData.id
                visible: transcriptionModels.busy && transcriptionModels.activeId === row.modelData.id
                status: transcriptionModels.status
                fraction: transcriptionModels.progress
                onCancelled: transcriptionModels.cancel()
            }
            SettingsText {
                visible: !!transcriptionModels.error && transcriptionModels.errorId === row.modelData.id
                text: transcriptionModels.error
            }
        }
    }
}
