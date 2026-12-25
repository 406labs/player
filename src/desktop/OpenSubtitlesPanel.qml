import QtQuick
import QtQuick.Controls.Basic

PanelPopup {
    id: panel
    signal settingsRequested()
    anchors.centerIn: parent
    width: Math.min(recovering ? 440 : 680, parent.width - 20)
    height: Math.min(recovering ? recovery.implicitHeight + padding * 2 : 510, parent.height - 20)
    padding: width < 440 ? 12 : 22
    modal: true; focus: true
    readonly property bool compact: availableWidth < 440
    readonly property bool recovering: onlineSubs.needsSignIn
    readonly property bool ready: !onlineSubs.busy && onlineSubs.configured && !recovering
    property int selectedLanguage: 0
    property bool submitted: false
    background: Rectangle { color: ui.background; border.color: ui.track; radius: 12 }

    onAboutToShow: {
        onlineSubs.initialize()
        selectedLanguage = prefs.subtitleSearchLanguage()
        query.text = onlineSubs.suggestion
        hash.checked = true
        matches.currentIndex = -1
        scroll.contentItem.contentY = 0
        tvmaze.prepareHints(onlineSubs.mediaPath)
    }
    function focusInput() {
        scroll.contentItem.contentY = 0
        if (recovering) password.forceActiveFocus()
        else { query.forceActiveFocus(); query.selectAll() }
    }
    onOpened: focusInput()
    onRecoveringChanged: {
        submitted = false
        remember.checked = false
        password.clear()
        if (opened) focusInput()
    }
    onAboutToHide: {
        password.clear()
        remember.checked = false
        if (submitted) onlineSubs.cancelLogin()
        submitted = false
        onlineSubs.cancel()
    }
    Connections {
        target: onlineSubs
        function onAttached() { panel.close() }
        function onMediaChanged() { panel.close() }
    }
    Connections {
        target: prefs
        function onSubtitleLanguageChanged() { panel.selectedLanguage = prefs.subtitleSearchLanguage() }
    }
    contentItem: ScrollView {
        id: scroll
        clip: true; contentWidth: width; contentHeight: panel.recovering ? recovery.height : form.height
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        Column {
            id: recovery
            visible: panel.recovering
            width: scroll.width; spacing: 14
            Item {
                width: parent.width; height: 28
                SettingsText { anchors.verticalCenter: parent.verticalCenter; title: true; text: qsTr("Sign in again") }
                CloseButton {
                    id: recoveryClose
                    objectName: "closeOnlineRecovery"
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    onClicked: panel.close()
                }
                SettingsButton {
                    anchors { right: recoveryClose.left; rightMargin: 6; verticalCenter: parent.verticalCenter }
                    enabled: !onlineSubs.busy
                    text: qsTr("Settings…")
                    onClicked: panel.settingsRequested()
                }
            }
            SettingsText {
                text: qsTr("Enter your OpenSubtitles password to continue as %1.").arg(onlineSubs.username)
                maximumLineCount: 3; elide: Text.ElideRight
            }
            SettingsField {
                id: password
                objectName: "onlineRecoveryPassword"
                height: 32; leftPadding: 10
                echoMode: TextInput.Password
                readOnly: onlineSubs.busy
                placeholderText: qsTr("Password"); Accessible.name: placeholderText
                onAccepted: if (signIn.enabled) signIn.clicked()
            }
            SettingsCheck {
                id: remember
                objectName: "onlineRecoveryRemember"
                enabled: !onlineSubs.busy && !onlineSubs.storageWarning
                text: onlineSubs.rememberLabel
            }
            SettingsText {
                objectName: "onlineRecoveryStoreProblem"
                visible: !!text; secondary: true
                text: onlineSubs.storageWarning
            }
            NoticeCard {
                objectName: "onlineRecoveryError"
                visible: panel.submitted && onlineSubs.settingsError
                text: onlineSubs.message
            }
            SettingsButton {
                id: signIn
                objectName: "onlineRecoverySubmit"
                width: parent.width; height: 34; primary: true
                text: onlineSubs.busy ? qsTr("Signing in…") : qsTr("Sign in again")
                enabled: !onlineSubs.busy && password.length > 0
                onClicked: {
                    panel.submitted = true
                    onlineSubs.signIn(onlineSubs.username, password.text, remember.checked)
                    password.clear()
                    password.forceActiveFocus()
                }
            }
            Row {
                width: parent.width; spacing: 8; layoutDirection: Qt.RightToLeft
                SettingsButton {
                    text: qsTr("Continue without account"); enabled: !onlineSubs.busy
                    onClicked: onlineSubs.signOut()
                }
            }
        }
        Column {
            id: form
            visible: !panel.recovering
            width: scroll.width; spacing: 12
            Item {
                width: parent.width; height: 28
                SettingsText { anchors.verticalCenter: parent.verticalCenter; title: true; text: qsTr("Find subtitles online") }
                CloseButton {
                    id: formClose
                    objectName: "closeOnlineSubtitles"
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    onClicked: panel.close()
                }
                SettingsButton {
                    anchors { right: formClose.left; rightMargin: 6; verticalCenter: parent.verticalCenter }
                    enabled: !onlineSubs.busy
                    text: panel.compact ? qsTr("Settings…") : qsTr("OpenSubtitles settings…")
                    onClicked: panel.settingsRequested()
                }
            }
            SettingsText { secondary: true; text: playback.title; maximumLineCount: 1; elide: Text.ElideMiddle }
            Row {
                width: parent.width; spacing: 8; enabled: !onlineSubs.busy
                SettingsField {
                    id: query
                    objectName: "onlineQuery"
                    width: parent.width - search.width - 8
                    placeholderText: qsTr("Movie or episode title"); Accessible.name: placeholderText
                    onAccepted: if (search.enabled) search.clicked()
                }
                SettingsButton {
                    id: search
                    objectName: "onlineSearchButton"
                    text: qsTr("Search"); enabled: panel.ready
                    onClicked: {
                        matches.currentIndex = -1
                        onlineSubs.search(query.text, panel.selectedLanguage, hash.checked, tvmaze.hints(onlineSubs.mediaPath))
                    }
                }
            }
            Grid {
                width: parent.width; columns: panel.compact ? 1 : 2
                verticalItemAlignment: Grid.AlignVCenter
                spacing: 8; enabled: !onlineSubs.busy
                SettingsChoice {
                    width: panel.compact ? parent.width : parent.width - hash.width - parent.spacing
                    label: qsTr("Language")
                    model: prefs.subtitleLanguages; currentIndex: panel.selectedLanguage
                    onChosen: index => panel.selectedLanguage = index
                }
                SettingsCheck { id: hash; width: Math.min(parent.width, implicitWidth); text: qsTr("Prefer file matches") }
            }
            NoticeCard {
                id: alert
                objectName: "onlineAlert"
                visible: !onlineSubs.busy && !!title
                readonly property bool setupFailed: !onlineSubs.configured && onlineSubs.settingsError
                title: setupFailed ? qsTr("OpenSubtitles setup failed") : onlineSubs.searchErrorTitle
                text: setupFailed ? onlineSubs.message : onlineSubs.status
                onVisibleChanged: if (visible) scroll.contentItem.contentY = 0
            }
            Rectangle {
                width: parent.width
                height: Math.max(120, panel.availableHeight - 243 - (alert.visible ? alert.height - 16 : 0))
                color: ui.panel; border.color: ui.border; radius: 8
                SettingsText {
                    objectName: "onlineEmpty"
                    visible: matches.count === 0 && !onlineSubs.busy && !alert.visible
                    anchors.centerIn: parent; width: parent.width - 24; horizontalAlignment: Text.AlignHCenter
                    secondary: true
                    text: onlineSubs.status || qsTr("Search OpenSubtitles to see available releases.")
                }
                BusyIndicator {
                    anchors.centerIn: parent
                    running: onlineSubs.busy && matches.count === 0
                }
                ListView {
                    id: matches
                    objectName: "onlineResults"
                    anchors.fill: parent; anchors.margins: 4
                    clip: true; currentIndex: -1
                    model: onlineSubs.results
                    ScrollBar.vertical: ScrollBar {}
                    delegate: ItemDelegate {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property bool selected: ListView.isCurrentItem
                        width: matches.width - 10; padding: 8; height: 70
                        Accessible.name: modelData.release
                        onClicked: matches.currentIndex = index
                        background: Rectangle {
                            radius: 6
                            color: row.selected ? ui.accent : row.hovered ? ui.field : "transparent"
                            border.color: row.visualFocus ? ui.ink : "transparent"
                        }
                        contentItem: Column {
                            spacing: 3
                            component Line: SettingsText {
                                maximumLineCount: 1; elide: Text.ElideRight
                                color: row.selected ? ui.accentInk : secondary ? ui.muted : ui.text
                            }
                            Line { heading: true; text: row.modelData.release }
                            Line { secondary: true; text: row.modelData.name }
                            Line {
                                secondary: true
                                text: [row.modelData.language.toUpperCase(),
                                       row.modelData.match ? qsTr("File match") : "",
                                       row.modelData.hearing ? qsTr("Hearing impaired") : "",
                                       row.modelData.downloads === 1 ? qsTr("1 download") :
                                           qsTr("%1 downloads").arg(row.modelData.downloads)].filter(Boolean).join("  ·  ")
                            }
                        }
                    }
                }
            }
            SettingsText {
                visible: !alert.visible && (!onlineSubs.configured || matches.count > 0 || !onlineSubs.status || onlineSubs.busy)
                text: !onlineSubs.configured ? qsTr("Add your API key in OpenSubtitles settings to start searching.")
                    : onlineSubs.status || qsTr("Choose a language, then search.")
            }
            SettingsCheck {
                objectName: "onlineSaveBeside"
                enabled: !onlineSubs.busy
                text: qsTr("Save beside media")
                checked: onlineSubs.saveBesideMedia
                onToggled: onlineSubs.saveBesideMedia = checked
            }
            Item {
                width: parent.width; height: 20
                SettingsButton {
                    visible: onlineSubs.hasMore; text: panel.compact ? qsTr("More") : qsTr("More results")
                    enabled: panel.ready; onClicked: onlineSubs.more()
                }
                Row {
                    anchors.right: parent.right; spacing: 8
                    SettingsButton {
                        objectName: "onlineDownload"
                        text: qsTr("Download & Use"); primary: true
                        enabled: panel.ready && matches.currentIndex >= 0 && matches.currentIndex < matches.count
                        onClicked: onlineSubs.download(matches.currentIndex)
                    }
                }
            }
        }
    }
}
