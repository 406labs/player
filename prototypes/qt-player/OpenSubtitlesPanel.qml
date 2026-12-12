import QtQuick
import QtQuick.Controls.Basic

Popup {
    id: panel
    signal settingsRequested()
    anchors.centerIn: parent
    width: Math.min(680, parent.width - 20)
    height: Math.min(510, parent.height - 20)
    padding: width < 440 ? 12 : 22
    modal: true; focus: true
    readonly property bool compact: availableWidth < 440
    readonly property bool ready: !onlineSubs.busy && onlineSubs.configured && !onlineSubs.needsSignIn
    property int selectedLanguage: onlineSubs.language
    background: Rectangle { color: ui.background; border.color: ui.track; radius: 12 }

    onAboutToShow: {
        onlineSubs.initialize()
        selectedLanguage = onlineSubs.language
        query.text = onlineSubs.suggestion
        hash.checked = true
        matches.currentIndex = -1
        scroll.contentItem.contentY = 0
        tvmaze.prepareHints(onlineSubs.mediaPath)
    }
    onOpened: { query.forceActiveFocus(); query.selectAll() }
    onClosed: onlineSubs.cancel()
    Connections {
        target: onlineSubs
        function onLanguageChanged() { panel.selectedLanguage = onlineSubs.language }
        function onAttached() { panel.close() }
        function onMediaChanged() { panel.close() }
    }
    contentItem: ScrollView {
        id: scroll
        clip: true; contentWidth: width; contentHeight: form.height
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        Column {
            id: form
            width: scroll.width; spacing: 12
            Item {
                width: parent.width; height: 21
                SettingsText { title: true; text: qsTr("Find subtitles online") }
                SettingsButton {
                    anchors.right: parent.right; enabled: !onlineSubs.busy
                    text: panel.compact ? qsTr("Settings…") : onlineSubs.needsSignIn
                          ? qsTr("Sign in again…") : qsTr("OpenSubtitles settings…")
                    onClicked: panel.settingsRequested()
                }
            }
            SettingsText { secondary: true; text: playback.title; maximumLineCount: 1; elide: Text.ElideMiddle }
            Row {
                width: parent.width; spacing: 8; enabled: !onlineSubs.busy
                SettingsField {
                    id: query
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
                spacing: 8; enabled: !onlineSubs.busy
                SettingsChoice {
                    width: panel.compact ? parent.width : parent.width - hash.width - 8
                    label: qsTr("Language")
                    model: onlineSubs.languages; currentIndex: panel.selectedLanguage
                    onChosen: index => panel.selectedLanguage = index
                }
                SettingsCheck { id: hash; width: 166; text: qsTr("Prefer file matches") }
            }
            Rectangle {
                width: parent.width; height: Math.max(120, panel.availableHeight - 243)
                color: ui.panel; border.color: ui.border; radius: 8
                SettingsText {
                    visible: matches.count === 0 && !onlineSubs.busy
                    anchors.centerIn: parent; width: parent.width - 24; horizontalAlignment: Text.AlignHCenter
                    secondary: true; text: qsTr("Search OpenSubtitles to see available releases.")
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
                text: !onlineSubs.configured ? qsTr("Add your API key in OpenSubtitles settings to start searching.")
                    : onlineSubs.needsSignIn ? qsTr("Sign in again in OpenSubtitles settings to use your account.")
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
                    SettingsButton { text: qsTr("Close"); onClicked: panel.close() }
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
