import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Window

PanelPopup {
    id: panel
    anchors.centerIn: parent
    width: Math.min(478, parent.width - 20)
    height: Math.min(body.implicitHeight + padding * 2 + 38 + scroll.anchors.bottomMargin, parent.height - 20)
    padding: width < 390 ? 12 : 20
    modal: true
    focus: true
    background: Rectangle { color: ui.background; border.color: ui.track; radius: 12 }

    property string modelId: ""
    property string language: "auto"
    property bool enhanced: false
    property bool setup: false
    property var consent: null
    readonly property var models: transcriptionModels.items.filter(item => !item.detector)
    readonly property var selected: models.find(item => item.id === modelId)
    readonly property bool busy: transcription.busy || transcriptionModels.busy
    readonly property bool needsFiles: !selected || !selected.ready ||
        (enhanced && !transcriptionModels.items.some(item => item.detector && item.ready))
    readonly property int audioId: playback.audioTracks.find(item => item.selected)?.trackId ?? -1
    readonly property string languageIssue: transcription.languageIssue(modelId,
        language === "auto" ? transcription.audioLanguage : language)
    readonly property string issue: {
        if (languageIssue) return languageIssue
        if (transcription.error) return transcription.error
        const failed = transcriptionModels.errorId
        return failed === modelId || (enhanced && failed === "silero") ? transcriptionModels.error : ""
    }
    onAudioIdChanged: reset()
    function reset() {
        language = "auto"
        modelId = transcriptionModels.preferred
        enhanced = false
        consent = null
    }
    function start() {
        const missing = transcriptionModels.missing(modelId, enhanced)
        if (missing.bytes > 0) {
            consent = missing
            scroll.contentItem.contentY = 0
            return
        }
        transcription.start(modelId, enhanced, language)
        if (transcription.busy) close()
    }
    function confirmDownload() {
        const missing = transcriptionModels.missing(modelId, enhanced)
        if (!missing.bytes) { consent = null; start(); return }
        if (missing.ids.join(",") !== consent.ids.join(",")) { consent = missing; return }
        consent = null
        transcription.start(modelId, enhanced, language, missing.ids)
        if (transcription.busy) close()
    }
    onAboutToShow: {
        transcriptionModels.refresh()
        if (!modelId || (!transcription.busy && !transcription.error && !transcription.resultPath))
            modelId = transcriptionModels.preferred
        setup = false
        consent = null
        scroll.contentItem.contentY = 0
    }
    onAboutToHide: modeDetails.close()
    onSetupChanged: scroll.contentItem.contentY = 0
    Connections {
        target: playback
        function onMediaChanging() { panel.reset(); panel.close() }
    }
    Connections {
        target: transcriptionModels
        function onPreferredChanged() {
            if (!transcription.busy && !panel.consent) panel.modelId = transcriptionModels.preferred
        }
    }

    Popup {
        id: modeDetails
        objectName: "generationModeDetails"
        parent: modeInfo
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        width: Math.min(338, panel.width - 8)
        x: (parent.width - width) / 2
        y: -height - 6
        margins: 8; padding: 12
        background: Rectangle { color: ui.dark ? ui.surface(.085) : ui.button; border.color: ui.track; radius: 10 }
        contentItem: Column {
            spacing: 10
            Repeater {
                model: quality.options
                Column {
                    required property int index
                    required property string modelData
                    width: parent.width; spacing: 3
                    SettingsText { heading: true; text: parent.modelData }
                    SettingsText { text: quality.descriptions[parent.index]; secondary: true }
                }
            }
        }
    }

    contentItem: Item {
        SettingsText {
            title: true
            text: panel.setup ? qsTr("Manage models") : qsTr("Generate subtitles")
            width: parent.width - closeButton.width - 8
        }
        SettingsButton {
            id: closeButton
            anchors { right: parent.right; top: parent.top }
            text: panel.setup ? qsTr("Back") : panel.busy ? qsTr("Hide") : qsTr("Close")
            height: 25
            onClicked: if (panel.setup) panel.setup = false; else panel.close()
        }
        ScrollView {
            id: scroll
            anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 38
                      bottom: parent.bottom; bottomMargin: footer.visible ? 48 : progress.visible ? progress.height + 12 : 0 }
            clip: true
            contentWidth: width
            contentHeight: body.implicitHeight
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            readonly property Item focused: Window.activeFocusItem
            onFocusedChanged: Qt.callLater(revealFocus)
            function revealFocus() {
                if (!focused || !focused.visualFocus || !panel.opened) return
                let current = focused
                while (current && current !== body) current = current.parent
                if (!current) return
                reveal(focused)
            }
            function reveal(item) {
                const y = item.mapToItem(body, 0, 0).y
                if (y < contentItem.contentY || item.height > height) contentItem.contentY = Math.max(0, y - 4)
                else if (y + item.height > contentItem.contentY + height)
                    contentItem.contentY = Math.min(contentHeight - height, y + item.height + 4 - height)
            }
            Column {
                id: body
                width: scroll.width - 8
                spacing: 14
                Loader {
                    id: modelLoader
                    objectName: "generationModels"
                    active: panel.setup
                    visible: active; width: parent.width
                    sourceComponent: LocalModels {
                        label: qsTr("Model")
                        modelId: panel.modelId
                        onChosen: id => panel.modelId = id
                        onReveal: section => scroll.reveal(section)
                    }
                }
                SettingsText {
                    visible: !panel.setup && !transcription.available
                    text: transcription.unavailable
                }
                Column {
                    visible: !panel.setup && !panel.consent && transcription.available
                    width: parent.width; spacing: 13
                    SettingsText {
                        objectName: "generationTrack"
                        text: qsTr("Audio · %1").arg(transcription.track)
                        maximumLineCount: 2; elide: Text.ElideRight; secondary: true
                    }
                    SettingsChoice {
                        id: languageChoice
                        objectName: "generationLanguage"
                        label: qsTr("Spoken language")
                        enabled: !panel.busy; height: 28
                        model: transcription.languages.map(item => item.name)
                        currentIndex: transcription.languages.findIndex(item => item.code === panel.language)
                        onChosen: index => panel.language = transcription.languages[index].code
                    }
                    Column {
                        width: parent.width; spacing: 6
                        SettingsChoice {
                            objectName: "generationModel"
                            label: qsTr("Model")
                            labelWidth: languageChoice.labelWidth
                            enabled: !panel.busy; height: 28
                            model: panel.models.map(item => item.name)
                            currentIndex: panel.models.findIndex(item => item.id === panel.modelId)
                            onChosen: index => panel.modelId = panel.models[index].id
                        }
                        SettingsText {
                            secondary: true
                            text: panel.selected ? panel.selected.detail + "\n" + panel.selected.availability +
                                (panel.selected.ready ? "" : " · " + panel.selected.size) : ""
                        }
                    }
                    Row {
                        spacing: 6
                        SettingsSegments {
                            id: quality
                            objectName: "generationMode"
                            label: qsTr("Quality")
                            enabled: !panel.busy
                            compact: panel.width < 400
                            options: [qsTr("Standard"), qsTr("Enhanced")]
                            descriptions: [
                                qsTr("Transcribes the audio locally in its original language and times each line to speech."),
                                qsTr("A second pass looks for missed dialogue. Silero checks repeated lines for speech. It takes about twice as long and may give the same result.")
                            ]
                            current: panel.enhanced ? 1 : 0
                            onChosen: index => panel.enhanced = index === 1
                        }
                        IconButton {
                            id: modeInfo
                            objectName: "generationModeInfo"
                            width: 28; height: 28; padding: 3
                            symbol: "info"
                            label: qsTr("Compare Standard and Enhanced")
                            selected: modeDetails.visible
                            ToolTip.visible: hovered && !selected
                            contentItem: HistoryGlyph { symbol: modeInfo.symbol; ink: modeInfo.hovered ? ui.text : ui.muted }
                            onClicked: if (selected) modeDetails.close(); else modeDetails.open()
                            Keys.onReturnPressed: clicked()
                            Keys.onEnterPressed: clicked()
                        }
                    }
                    SettingsText {
                        objectName: "generationIssue"
                        visible: !!text && !panel.busy
                        text: panel.issue
                    }
                    SettingsCard {
                        visible: !!transcription.resultPath && !panel.busy
                        spacing: 8
                        SettingsText { heading: true; text: transcription.resultTitle }
                        SettingsText {
                            text: transcription.saved ? qsTr("Saved to %1").arg(transcription.resultPath)
                                 : qsTr("Available in this video’s subtitle picker.")
                            secondary: true; maximumLineCount: 2; elide: Text.ElideMiddle
                        }
                        SettingsText { visible: !!text; text: transcription.busy ? "" : transcription.status }
                        Flow {
                            width: parent.width; spacing: 6
                            visible: !transcription.saved
                            SettingsButton {
                                objectName: "generationSave"
                                text: qsTr("Save beside video"); height: 26
                                onClicked: transcription.saveBeside()
                            }
                            SettingsButton {
                                text: qsTr("Choose folder…"); height: 26
                                onClicked: {
                                    const folder = shell.chooseSubtitleFolder()
                                    if (folder.toString()) transcription.saveTo(folder)
                                }
                            }
                        }
                    }
                }
                Column {
                    objectName: "generationConsent"
                    width: parent.width; spacing: 12
                    visible: !panel.setup && !!panel.consent
                    SettingsText { heading: true; text: qsTr("Download models from Hugging Face?") }
                    SettingsText { text: panel.consent ? panel.consent.names.join("\n") : "" }
                    SettingsText {
                        secondary: true
                        text: panel.consent ? qsTr("%1 total. Player will keep these files for offline use, then start generating subtitles.").arg(panel.consent.size) : ""
                    }
                }
            }
        }
        TranscriptionProgress {
            id: progress
            objectName: "generationProgress"
            anchors.bottom: parent.bottom
            visible: panel.busy && !panel.setup
            status: transcription.busy ? transcription.status : transcriptionModels.status
            fraction: transcription.busy ? transcription.progress : transcriptionModels.progress
            onCancelled: if (transcription.busy) transcription.cancel(); else transcriptionModels.cancel()
        }
        Item {
            id: footer
            visible: !panel.setup && !panel.busy && transcription.available
            anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
            height: 30
            SettingsButton {
                objectName: "manageModels"
                height: parent.height
                text: panel.consent ? qsTr("Cancel") : qsTr("Manage models…")
                onClicked: if (panel.consent) panel.consent = null; else panel.setup = true
            }
            SettingsButton {
                objectName: "generateStart"
                anchors.right: parent.right
                height: parent.height
                primary: true
                enabled: !!panel.selected && !panel.languageIssue
                text: panel.consent ? qsTr("Download and start") : panel.needsFiles ? qsTr("Download…")
                     : transcription.error && !transcription.resultPath ? qsTr("Retry") : qsTr("Generate")
                onClicked: if (panel.consent) panel.confirmDownload(); else panel.start()
            }
        }
    }
}
