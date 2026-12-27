import QtQuick
import QtQuick.Controls.Basic

PanelPopup {
    id: panel
    signal settingsRequested()
    anchors.centerIn: parent
    width: Math.min(680, parent.width - 20)
    height: Math.min(510, parent.height - 20)
    padding: width < 440 ? 12 : 22
    modal: true; focus: true
    readonly property bool compact: availableWidth < 440
    readonly property bool ready: !onlineSubs.busy && onlineSubs.configured
    property int selectedLanguage: 0
    background: Rectangle { color: ui.background; border.color: ui.track; radius: 12 }

    onAboutToShow: {
        onlineSubs.initialize()
        selectedLanguage = prefs.subtitleSearchLanguage()
        query.text = onlineSubs.suggestion
        matches.currentIndex = -1
        scroll.contentItem.contentY = 0
        tvmaze.prepareHints(onlineSubs.mediaPath)
    }
    function focusInput() {
        scroll.contentItem.contentY = 0
        query.forceActiveFocus()
        query.selectAll()
    }
    onOpened: focusInput()
    onAboutToHide: onlineSubs.cancel()
    Connections {
        target: onlineSubs
        function onAttached() { panel.close() }
        function onMediaChanged() { panel.close() }
    }
    Connections {
        target: prefs
        function onSubtitleLanguageChanged() { panel.selectedLanguage = prefs.subtitleSearchLanguage() }
    }
    contentItem: Item {
        // The heading and its buttons stay put while the form scrolls, so the X is always in view.
        Item {
            id: header
            width: parent.width
            height: Math.max(closeButton.height, heading.implicitHeight)
            SettingsText {
                id: heading
                objectName: "onlineHeading"
                anchors.verticalCenter: parent.verticalCenter
                // Narrow windows wrap the heading rather than run it under the buttons.
                width: parent.width - settingsButton.width - closeButton.width - 16
                title: true; wrapMode: Text.Wrap
                text: qsTr("Find subtitles online")
            }
            SettingsButton {
                id: settingsButton
                objectName: "onlineSettings"
                anchors { right: closeButton.left; rightMargin: 6; verticalCenter: parent.verticalCenter }
                enabled: !onlineSubs.busy
                text: panel.compact ? qsTr("Settings…") : qsTr("SubDL settings…")
                onClicked: panel.settingsRequested()
            }
            CloseButton {
                id: closeButton
                objectName: "closeOnlineSubtitles"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                onClicked: panel.close()
            }
        }
        ScrollView {
            id: scroll
            objectName: "onlineScroll"
            anchors { left: parent.left; right: parent.right; top: header.bottom; topMargin: 12; bottom: parent.bottom }
            clip: true; contentWidth: width; contentHeight: form.height
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Column {
                id: form
                width: scroll.width; spacing: 12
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
                            onlineSubs.search(query.text, panel.selectedLanguage, tvmaze.hints(onlineSubs.mediaPath))
                        }
                    }
                }
                SettingsChoice {
                    enabled: !onlineSubs.busy
                    width: parent.width
                    label: qsTr("Language")
                    model: prefs.subtitleLanguages; currentIndex: panel.selectedLanguage
                    onChosen: index => panel.selectedLanguage = index
                }
                NoticeCard {
                    id: alert
                    objectName: "onlineAlert"
                    visible: !onlineSubs.busy && !!title
                    readonly property bool setupFailed: !onlineSubs.configured && onlineSubs.settingsError
                    title: setupFailed ? qsTr("SubDL setup failed") : onlineSubs.searchErrorTitle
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
                        text: onlineSubs.status || qsTr("Search SubDL to see available releases.")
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
                                           row.modelData.match ? qsTr("Release match") : "",
                                           row.modelData.hearing ? qsTr("Hearing impaired") : ""].filter(Boolean).join("  ·  ")
                                }
                            }
                        }
                    }
                }
                SettingsText {
                    visible: !alert.visible && (!onlineSubs.configured || matches.count > 0 || !onlineSubs.status || onlineSubs.busy)
                    text: !onlineSubs.configured ? qsTr("Player finds subtitles on SubDL. Add your own free API key in SubDL settings to start searching.")
                        : onlineSubs.status || qsTr("Choose a language, then search.")
                }
                Item {
                    width: parent.width; height: beside.height
                    SettingsCheck {
                        id: beside
                        objectName: "onlineSaveBeside"
                        enabled: !onlineSubs.busy
                        text: qsTr("Save beside media")
                        checked: onlineSubs.saveBesideMedia
                        onToggled: onlineSubs.saveBesideMedia = checked
                    }
                    SettingsText {
                        objectName: "onlineAllowanceLeft"
                        visible: !panel.compact && !!text
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - beside.implicitWidth - 16; horizontalAlignment: Text.AlignRight
                        maximumLineCount: 1; elide: Text.ElideRight
                        secondary: true; text: onlineSubs.allowance
                    }
                }
                Item {
                    width: parent.width; height: 20
                    SettingsButton {
                        visible: onlineSubs.hasMore; text: panel.compact ? qsTr("More") : qsTr("More results")
                        enabled: panel.ready; onClicked: onlineSubs.searchMore()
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
}
