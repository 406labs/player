import QtQuick
import QtQuick.Controls.Basic

PanelPopup {
    id: panel
    anchors.centerIn: parent
    width: Math.min(470, parent.width - 20)
    height: Math.min(body.implicitHeight + padding * 2 + 38 + scroll.anchors.bottomMargin, parent.height - 20)
    padding: width < 390 ? 12 : 20
    modal: true
    focus: true
    background: Rectangle { color: ui.background; border.color: ui.track; radius: 12 }

    property string sourceCode: "auto"
    property string targetCode: ""
    property bool consent: false
    property bool showResult: false
    readonly property bool resultOnly: showResult && !!subtitleTranslation.resultPath && !panel.busy
    function show(details) {
        showResult = details || subtitleTranslation.resultSelected
        open()
    }
    readonly property var modelFile: translationModels.items.find(item => item.id === translationModels.preferred)
    readonly property var languages: subtitleTranslation.languages
    readonly property var names: languages.map(item => item.name)
    readonly property bool busy: subtitleTranslation.busy || translationModels.busy
    readonly property bool available: playback.subtitles && subtitleTranslation.available
    readonly property int trackId: playback.subtitleTracks.find(item => item.selected)?.trackId ?? -1
    readonly property string issue: {
        if (resultOnly) return subtitleTranslation.error
        if (transcription.busy) return qsTr("Wait for subtitle generation to finish before translating.")
        if (!available) return subtitleTranslation.unavailable || qsTr("Select a text subtitle track first.")
        if (sourceCode === targetCode) return qsTr("Choose a different target language.")
        return subtitleTranslation.error || translationModels.error
    }

    function reset() {
        sourceCode = subtitleTranslation.sourceLanguage
        targetCode = subtitleTranslation.preferredTarget
        consent = false
    }
    onTrackIdChanged: if (!subtitleTranslation.busy) reset()
    onAboutToShow: {
        translationModels.refresh()
        if (!subtitleTranslation.error || !targetCode) reset()
        consent = false
        scroll.contentItem.contentY = 0
    }
    Connections {
        target: playback
        function onMediaChanging() { panel.close() }
    }
    Connections {
        target: prefs
        function onSubtitleLanguageChanged() { if (!panel.busy) panel.reset() }
    }
    Connections {
        target: subtitleTranslation
        function onTranslated() { panel.reset(); panel.showResult = true }
    }
    contentItem: Item {
        SettingsText {
            title: true; text: panel.resultOnly ? qsTr("Translation ready") : qsTr("Translate subtitles")
            width: parent.width - closeButton.width - 8
        }
        SettingsButton {
            id: closeButton
            anchors { right: parent.right; top: parent.top }
            text: panel.busy ? qsTr("Hide") : qsTr("Close")
            height: 25; onClicked: panel.close()
        }
        TranscriptionProgress {
            id: progress
            objectName: "translationProgress"
            anchors.bottom: parent.bottom
            visible: panel.busy
            status: subtitleTranslation.busy ? subtitleTranslation.status : translationModels.status
            fraction: subtitleTranslation.busy ? subtitleTranslation.progress : translationModels.progress
            onCancelled: if (subtitleTranslation.busy) subtitleTranslation.cancel(); else translationModels.cancel()
        }
        ScrollView {
            id: scroll
            anchors { fill: parent; topMargin: 38; bottomMargin: progress.visible ? progress.height + 12 : 0 }
            clip: true
            contentWidth: width
            contentHeight: body.implicitHeight
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Column {
                id: body
                width: scroll.width - 8; spacing: 14
                SubtitleResult {
                    service: subtitleTranslation; saveName: "translationSave"
                    visible: panel.resultOnly
                }
                SettingsButton {
                    objectName: "translationAnother"
                    visible: panel.resultOnly && panel.available
                    height: 26; text: qsTr("Translate selected track…")
                    onClicked: { panel.showResult = false; panel.reset() }
                }
                Column {
                    width: parent.width; spacing: 12
                    visible: !panel.resultOnly && (panel.available || subtitleTranslation.busy) && !panel.consent
                    SettingsText {
                        objectName: "translationTrack"
                        text: qsTr("Subtitles · %1").arg(subtitleTranslation.track)
                        maximumLineCount: 2; elide: Text.ElideRight; secondary: true
                    }
                    SettingsChoice {
                        id: source
                        objectName: "translationSource"
                        label: qsTr("Translate from")
                        enabled: !panel.busy; height: 28
                        model: [qsTr("Auto")].concat(panel.names)
                        currentIndex: panel.languages.findIndex(item => item.code === panel.sourceCode) + 1
                        onChosen: index => panel.sourceCode = index ? panel.languages[index - 1].code : "auto"
                    }
                    SettingsChoice {
                        objectName: "translationTarget"
                        label: qsTr("Translate to")
                        labelWidth: source.labelWidth
                        enabled: !panel.busy; height: 28
                        model: panel.names
                        currentIndex: panel.languages.findIndex(item => item.code === panel.targetCode)
                        onChosen: index => panel.targetCode = panel.languages[index].code
                    }
                    SettingsText {
                        visible: !panel.busy
                        secondary: true
                        text: qsTr("Player translates the selected text on this computer and adds a separate subtitle track with the same timing.")
                    }
                    Column {
                        width: parent.width; spacing: 8
                        visible: !panel.modelFile.ready && !panel.busy
                        SettingsText {
                            heading: true
                            text: panel.modelFile.name + " · " + panel.modelFile.size
                        }
                        SettingsText { secondary: true; text: panel.modelFile.availability }
                        Flow {
                            width: parent.width; spacing: 6
                            SettingsButton {
                                objectName: "translationUseFound"
                                visible: !!panel.modelFile.candidate.toString()
                                height: 26; text: qsTr("Verify and use")
                                onClicked: translationModels.link(panel.modelFile.id, panel.modelFile.candidate)
                            }
                            SettingsButton {
                                objectName: "translationLink"
                                visible: !panel.modelFile.managed
                                height: 26; text: qsTr("Already downloaded?")
                                onClicked: {
                                    const url = shell.chooseLocalModel(panel.modelFile.name, true)
                                    if (url.toString()) translationModels.link(panel.modelFile.id, url)
                                }
                            }
                        }
                    }
                }
                Column {
                    objectName: "translationConsent"
                    visible: panel.consent
                    width: parent.width; spacing: 8
                    SettingsText { heading: true; text: qsTr("Download from Hugging Face?") }
                    SettingsText { text: panel.modelFile.name + " · " + panel.modelFile.size }
                    SettingsText {
                        secondary: true
                        text: qsTr("Player will keep the model for offline use and start translating. Your subtitles stay on this computer.")
                    }
                }
                SettingsText {
                    objectName: "translationIssue"
                    visible: !panel.busy && !!text
                    text: panel.issue
                }
                Flow {
                    width: parent.width; spacing: 8
                    visible: panel.available && !panel.busy && !panel.resultOnly
                    layoutDirection: Qt.RightToLeft
                    SettingsButton {
                        objectName: "translateStart"
                        primary: true; height: 30
                        enabled: panel.sourceCode !== panel.targetCode && !transcription.busy &&
                                 (!panel.modelFile.managed || panel.modelFile.ready)
                        text: panel.consent ? qsTr("Download and translate") : !panel.modelFile.ready ? qsTr("Download…")
                            : subtitleTranslation.error && !subtitleTranslation.resultPath ? qsTr("Retry") : qsTr("Translate")
                        onClicked: {
                            if (!panel.modelFile.ready && !panel.consent) {
                                panel.consent = true
                                scroll.contentItem.contentY = 0
                                return
                            }
                            const approved = panel.consent
                            panel.consent = false
                            subtitleTranslation.start(panel.sourceCode, panel.targetCode, approved)
                            if (subtitleTranslation.busy) panel.close()
                        }
                    }
                    SettingsButton {
                        visible: panel.consent; height: 30
                        text: qsTr("Cancel"); onClicked: panel.consent = false
                    }
                }
            }
        }
    }
}
