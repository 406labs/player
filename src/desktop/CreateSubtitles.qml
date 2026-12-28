import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Window

PanelPopup {
    id: panel
    anchors.centerIn: parent
    width: Math.min(470, parent.width - 20)
    height: Math.min(body.implicitHeight + padding * 2 + 38 + scroll.anchors.bottomMargin, parent.height - 20)
    padding: width < 390 ? 12 : 20
    modal: true
    focus: true
    background: Rectangle { color: ui.background; border.color: ui.track; radius: 12 }

    property var consent: null
    // Opened from the message that says subtitles are ready.
    property bool showResult: false
    readonly property bool hasResult: !!transcription.resultPath || !!subtitleTranslation.resultPath
    readonly property bool resultOnly: showResult && hasResult && !creation.busy && !creation.error
    readonly property string issue: creation.error || creation.issue
    readonly property var languages: creation.languages
    // Player couldn't tell what the subtitles are in, and nobody has said it yet.
    readonly property bool asks: creation.unsure && !creation.chosenLanguage
    // The video has them already, in the language that's asked for.
    readonly property var existing: creation.existing
    readonly property bool exists: !creation.busy && !!existing.text
    readonly property bool existsOnScreen: exists && existing.selected && playback.subtitles
    readonly property bool narrow: width < 400
    signal settingsRequested()

    component Hint: SettingsText {
        required property SettingsChoice field
        x: field.stacked ? 0 : field.labelWidth + 8
        width: parent.width - x
        secondary: true; font.pixelSize: 12
        text: field.description
        Accessible.ignored: true
    }

    function nameOf(code) { return (languages.find(item => item.code === code) || {}).name || code }
    function show(details) {
        showResult = details
        open()
    }
    function create() {
        const missing = creation.missing
        // Ask again if what's missing changed since the question.
        if (missing.bytes > 0 && (!consent || missing.ids.join() !== consent.ids.join())) {
            consent = missing
            scroll.contentItem.contentY = 0
            return
        }
        consent = null
        creation.start(missing.ids)
        if (creation.busy) close()
    }
    onAboutToShow: {
        creation.refresh()
        consent = null
        scroll.contentItem.contentY = 0
    }
    Connections {
        target: playback
        function onMediaChanging() { panel.close() }
    }
    Connections {
        target: creation
        function onChanged() {
            // The question is about files that no longer match the choices.
            if (panel.consent && creation.missing.ids.join() !== panel.consent.ids.join()) panel.consent = null
        }
        function onCreated() { panel.showResult = true }
    }
    Connections {
        target: languageModels
        function onChanged() { if (panel.visible && !languageModels.busy) creation.identify() }
    }
    Connections {
        target: prefs
        function onSubtitleLanguageChanged() { if (!creation.busy) creation.reset() }
    }

    contentItem: Item {
        SettingsText {
            title: true
            text: panel.resultOnly ? qsTr("Subtitles ready") : qsTr("Create subtitles")
            width: parent.width - closeButton.width - 8
        }
        CloseButton {
            id: closeButton
            objectName: "closeCreateSubtitles"
            anchors { right: parent.right; top: parent.top; topMargin: -2 }
            // Closing doesn't stop the job, so say so while one runs.
            label: creation.busy ? qsTr("Hide. Creating subtitles continues") : qsTr("Close")
            onClicked: panel.close()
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
                SettingsText {
                    visible: !creation.available && !panel.resultOnly
                    text: creation.issue
                }
                Column {
                    objectName: "createForm"
                    visible: creation.available && !panel.resultOnly && !panel.consent
                    width: parent.width; spacing: 13
                    Column {
                        width: parent.width; spacing: 5
                        SettingsChoice {
                            id: target
                            objectName: "createTarget"
                            label: qsTr("Subtitles in")
                            description: qsTr("The language you want to read.")
                            stacked: panel.narrow
                            labelWidth: stacked ? width : Math.max(implicitLabelWidth, from.implicitLabelWidth, spoken.implicitLabelWidth)
                            enabled: !creation.busy; height: inputTop + 28
                            model: creation.targets.map(item => item.name)
                            currentIndex: creation.targets.findIndex(item => item.code === creation.target)
                            onChosen: index => creation.target = creation.targets[index].code
                        }
                        Hint { field: target }
                    }
                    Column {
                        width: parent.width; spacing: 5
                        SettingsChoice {
                            id: from
                            objectName: "createSource"
                            label: qsTr("Made from")
                            description: qsTr("What Player uses to make them: the sound, or subtitles this video already has.")
                            stacked: panel.narrow; labelWidth: target.labelWidth
                            enabled: !creation.busy; height: inputTop + 28
                            model: creation.sources.map(item => item.name)
                            currentIndex: creation.sources.findIndex(item => item.key === creation.source)
                            refused: creation.refused
                            onChosen: index => creation.source = creation.sources[index].key
                        }
                        Hint { field: from }
                    }
                    Column {
                        id: more
                        visible: !creation.busy && creation.asksLanguage
                        width: parent.width; spacing: 13
                        Column {
                            width: parent.width; spacing: 5
                            SettingsChoice {
                                id: spoken
                                objectName: "createLanguage"
                                readonly property string picked: creation.chosenLanguage && !creation.transcribes ? panel.nameOf(creation.chosenLanguage) : ""
                                label: creation.transcribes ? qsTr("Spoken language") : qsTr("Written in")
                                description: creation.transcribes ? qsTr("The language people speak in the video.")
                                    : panel.asks ? qsTr("Choose the language of those subtitles.") : qsTr("The language of those subtitles.")
                                stacked: panel.narrow; labelWidth: target.labelWidth; height: inputTop + 28
                                model: (creation.transcribes ? [] : [qsTr("Auto")]).concat(panel.languages.map(item => item.name))
                                // For subtitles, only what someone chose is a choice. The rest is what Player found.
                                currentIndex: creation.transcribes ? panel.languages.findIndex(item => item.code === creation.language)
                                    : panel.languages.findIndex(item => item.code === creation.chosenLanguage) + 1
                                displayText: creation.transcribes ? panel.nameOf(creation.language)
                                    : picked || (creation.detecting ? qsTr("Auto · finding out…") : panel.asks ? qsTr("Auto · not sure")
                                        : creation.detectedLanguage ? qsTr("Auto · %1 detected").arg(panel.nameOf(creation.detectedLanguage)) : qsTr("Auto"))
                                onChosen: index => {
                                    const at = creation.transcribes ? index : index - 1
                                    creation.language = at < 0 ? "auto" : panel.languages[at].code
                                }
                            }
                            Hint {
                                objectName: "createLanguageHint"
                                field: spoken
                                heading: panel.asks
                                color: panel.asks ? (ui.dark ? "#ffc266" : "#7d4a00") : ui.muted
                            }
                        }
                        Column {
                            id: detector
                            objectName: "createDetector"
                            readonly property var file: languageModels.items[0]
                            visible: !creation.transcribes && creation.language === "auto" && !file.managed && !file.link
                            width: parent.width; spacing: 8
                            SettingsText {
                                secondary: true
                                text: languageModels.busy ? languageModels.status : languageModels.formError ||
                                    qsTr("Player can find out the language by itself. It needs a one-time download from %1 (%2).").arg(detector.file.host).arg(detector.file.size)
                            }
                            SettingsButton {
                                objectName: "createDetectorDownload"
                                enabled: !languageModels.busy
                                height: 25; text: qsTr("Download language detector")
                                onClicked: languageModels.download(detector.file.id, false)
                            }
                        }
                        Item {
                            id: quality
                            objectName: "createModel"
                            visible: creation.transcribes
                            readonly property bool stacked: panel.width < 400
                            width: parent.width; height: cards.y + cards.height
                            SettingsText {
                                id: qualityLabel
                                width: quality.stacked ? parent.width : target.labelWidth
                                y: quality.stacked ? 0 : 9
                                text: qsTr("Quality")
                            }
                            Row {
                                id: cards
                                objectName: "createQualities"
                                x: quality.stacked ? 0 : target.labelWidth + 8
                                y: quality.stacked ? qualityLabel.height + 6 : 0
                                width: parent.width - x; spacing: 8
                                // Both cards are as tall as the one with more text.
                                readonly property real cardHeight: Math.max(0, ...Array.from(children, item => item.implicitHeight || 0))
                                Repeater {
                                    id: qualities
                                    // A count keeps the cards, and the focus, when the choice changes.
                                    model: creation.qualities.length
                                    Button {
                                        id: card
                                        required property int index
                                        readonly property var option: creation.qualities[index] || ({})
                                        readonly property bool chosen: option.id === creation.model
                                        objectName: "createQuality" + index
                                        width: (cards.width - cards.spacing * (qualities.count - 1)) / qualities.count
                                        height: cards.cardHeight
                                        padding: 9; leftPadding: 10
                                        hoverEnabled: true
                                        text: option.name || ""
                                        Accessible.role: Accessible.RadioButton
                                        Accessible.name: qsTr("Quality") + " " + text
                                        Accessible.description: option.detail || ""
                                        Accessible.checked: chosen
                                        onClicked: creation.chooseModel(option.id)
                                        Keys.onPressed: event => {
                                            if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                                                const step = event.key === Qt.Key_Left ? -1 : 1
                                                qualities.itemAt((index + step + qualities.count) % qualities.count).forceActiveFocus(Qt.TabFocusReason)
                                                event.accepted = true
                                            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                                card.clicked()
                                                event.accepted = true
                                            }
                                        }
                                        background: Rectangle {
                                            radius: 8
                                            color: card.chosen ? ui.surface(.12) : card.hovered ? ui.field : "transparent"
                                            border.width: card.chosen || card.visualFocus ? 2 : 1
                                            border.color: card.visualFocus ? ui.ink : card.chosen ? ui.accent : ui.track
                                        }
                                        contentItem: Column {
                                            spacing: 4
                                            Row {
                                                width: parent.width; spacing: 6
                                                Rectangle {
                                                    id: dot
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    width: 14; height: 14; radius: 7
                                                    color: card.chosen ? ui.accent : "transparent"
                                                    border.color: card.chosen ? ui.accent : ui.muted
                                                    Rectangle { anchors.centerIn: parent; visible: card.chosen; width: 6; height: 6; radius: 3; color: ui.accentInk }
                                                }
                                                SettingsText { width: parent.width - dot.width - 6; heading: true; text: card.text }
                                            }
                                            SettingsText { font.pixelSize: 12; secondary: true; text: card.option.detail || "" }
                                        }
                                    }
                                }
                            }
                        }
                        SettingsText {
                            objectName: "createModelNote"
                            x: quality.stacked ? 0 : target.labelWidth + 8; width: parent.width - x
                            visible: creation.transcribes && !creation.qualities.some(item => item.id === creation.model)
                            secondary: true
                            text: qsTr("Using %1.").arg(creation.modelName)
                        }
                        SettingsText {
                            objectName: "createSettings"
                            x: quality.stacked ? 0 : target.labelWidth + 8; width: parent.width - x
                            visible: creation.transcribes
                            secondary: true; textFormat: Text.StyledText; linkColor: ui.accent
                            text: qsTr("Use other models or your own files in <a href='models'>Settings</a>.")
                            onLinkActivated: { panel.close(); panel.settingsRequested() }
                        }
                    }
                    // Choices above, what comes of them below.
                    Rectangle { visible: !creation.busy; width: parent.width; height: 1; color: ui.border }
                    SettingsText { objectName: "createPlan"; visible: !creation.busy && !creation.issue && !panel.exists; text: creation.plan }
                    NoticeCard {
                        objectName: "createExisting"
                        visible: panel.exists
                        caution: true
                        title: (panel.existsOnScreen ? qsTr("This video already has %1 subtitles, and they’re on")
                                                     : qsTr("This video already has %1 subtitles")).arg(panel.existing.language || "")
                        text: panel.existing.text || ""
                        action: panel.existsOnScreen ? "" : qsTr("Turn them on")
                        onActed: {
                            playback.chooseTrack(false, panel.existing.trackId)
                            panel.close()
                        }
                    }
                    NoticeCard {
                        objectName: "createEffort"
                        visible: !creation.busy && !creation.issue && !!creation.effort && !creation.memoryWarning && !panel.exists
                        caution: true
                        title: qsTr("Heavy work for your computer")
                        text: creation.effort
                    }
                    NoticeCard {
                        objectName: "createMemory"
                        visible: !creation.busy && !creation.issue && !!creation.memoryWarning
                        title: qsTr("This may not fit in memory")
                        text: creation.memoryWarning
                    }
                    SettingsText {
                        objectName: "createIssue"
                        visible: !!text && !creation.busy
                        text: panel.issue
                    }
                }
                SubtitleResult {
                    service: subtitleTranslation; saveName: "translationSave"
                    visible: panel.resultOnly && !!subtitleTranslation.resultPath
                }
                SubtitleResult {
                    service: transcription; saveName: "transcriptionSave"
                    visible: panel.resultOnly && !!transcription.resultPath
                }
                SettingsButton {
                    objectName: "createAnother"
                    visible: panel.resultOnly && creation.available
                    height: 26; text: qsTr("Create other subtitles…")
                    onClicked: { panel.showResult = false; creation.reset() }
                }
                Column {
                    objectName: "createConsent"
                    width: parent.width; spacing: 12
                    visible: !!panel.consent
                    SettingsText { heading: true; text: qsTr("Download from Hugging Face?") }
                    SettingsText { text: panel.consent ? panel.consent.names.join("\n") : "" }
                    SettingsText {
                        secondary: true
                        text: panel.consent ? qsTr("%1 in total. Player keeps these files, so you only download them once. Your audio and subtitles stay on this computer.").arg(panel.consent.size) : ""
                    }
                    SettingsText {
                        objectName: "createLostLinks"
                        visible: !!panel.consent && panel.consent.links.length > 0
                        text: panel.consent ? qsTr("Player can’t find or read a file you linked before and will use the download instead. If it’s on a disk you can reconnect, cancel and connect it first:\n%1").arg(panel.consent.links.join("\n")) : ""
                        wrapMode: Text.WrapAnywhere
                    }
                }
            }
        }
        TranscriptionProgress {
            id: progress
            objectName: "createProgress"
            anchors.bottom: parent.bottom
            visible: creation.busy
            status: creation.status
            detail: creation.timeLeft
            fraction: creation.progress
            onCancelled: creation.cancel()
        }
        Item {
            id: footer
            visible: !creation.busy && creation.available && !panel.resultOnly
            anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
            height: 30
            SettingsButton {
                objectName: "createBack"
                visible: !!panel.consent
                height: parent.height
                text: qsTr("Cancel")
                onClicked: panel.consent = null
            }
            SettingsText {
                objectName: "createDownload"
                visible: !panel.consent && !creation.issue && creation.missing.bytes > 0
                anchors { left: parent.left; right: start.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                secondary: true
                text: qsTr("One-time download: %1").arg(creation.missing.size)
            }
            SettingsButton {
                id: start
                objectName: "createStart"
                anchors.right: parent.right
                height: parent.height
                primary: true
                enabled: !creation.issue && !panel.asks
                text: panel.consent ? qsTr("Download and create") : creation.error ? qsTr("Try again")
                    : creation.memoryWarning || panel.exists ? qsTr("Create anyway") : qsTr("Create")
                onClicked: panel.create()
            }
        }
    }
}
