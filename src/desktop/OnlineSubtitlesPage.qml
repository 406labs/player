import QtQuick
import QtQuick.Controls.Basic

Column {
    id: page
    signal styling()
    property bool changing: false
    readonly property bool enteringKey: changing || !onlineSubs.configured
    // Settings stays open on a click outside while a key is typed or checked.
    readonly property bool unsaved: apiKey.text.length > 0 || onlineSubs.checkingKey
    spacing: 14
    Component.onCompleted: onlineSubs.initialize()
    Component.onDestruction: onlineSubs.cancelKeyCheck()
    Connections {
        target: onlineSubs
        function onCredentialsSaved() {
            page.changing = false
            apiKey.clear()
        }
    }
    SettingsText { title: true; text: qsTr("SubDL") }
    SettingsText { text: qsTr("Find and download subtitles for the video you’re watching.") }
    SettingsCheck {
        objectName: "saveBesideMedia"
        text: qsTr("Save downloaded subtitles beside the media file")
        checked: onlineSubs.saveBesideMedia
        onToggled: onlineSubs.saveBesideMedia = checked
        enabled: !onlineSubs.busy
    }
    SettingsText {
        secondary: true
        text: qsTr("Also available in the download panel. Existing files are kept and Player retains a local copy for reuse.")
    }
    SettingsCard {
        spacing: 16
        SettingsText { objectName: "credentialsHeading"; heading: true; text: qsTr("API key") }
        SettingsText {
            visible: page.enteringKey
            text: qsTr("Player searches with your own SubDL key. Create a free SubDL account, copy the key from your account page and paste it here. Player never asks for your SubDL password.")
        }
        NoticeCard {
            objectName: "onlineStorageWarning"
            visible: !!text && !(onlineSubs.settingsError && onlineSubs.message.includes(text))
            text: onlineSubs.storageWarning
        }
        Column {
            visible: page.enteringKey; enabled: !onlineSubs.busy || onlineSubs.checkingKey
            width: parent.width; spacing: 10
            Row {
                width: parent.width; spacing: 8
                SettingsField {
                    id: apiKey
                    objectName: "onlineKey"
                    width: parent.width - save.width - 8 - (cancel.visible ? cancel.width + 8 : 0)
                    placeholderText: qsTr("SubDL API key"); Accessible.name: placeholderText
                    echoMode: TextInput.Password
                    readOnly: onlineSubs.checkingKey
                    onTextEdited: if (onlineSubs.keyError) onlineSubs.cancelKeyCheck()
                    onAccepted: if (save.enabled) save.clicked()
                }
                SettingsButton {
                    id: cancel
                    objectName: "onlineCancelKey"
                    text: qsTr("Cancel"); visible: onlineSubs.configured || onlineSubs.checkingKey
                    onClicked: { onlineSubs.cancelKeyCheck(); page.changing = false; apiKey.clear() }
                }
                SettingsButton {
                    id: save
                    objectName: "onlineSaveKey"
                    text: onlineSubs.checkingKey ? qsTr("Checking…") : qsTr("Save key")
                    enabled: !onlineSubs.busy && apiKey.text.trim().length > 0
                    onClicked: onlineSubs.saveKey(apiKey.text)
                }
            }
            NoticeCard {
                objectName: "onlineKeyError"
                visible: onlineSubs.keyError
                text: onlineSubs.message
            }
            SettingsText {
                textFormat: Text.StyledText; linkColor: ui.accent
                text: qsTr("<a href='key'>Get a free API key from SubDL…</a>")
                onLinkActivated: Qt.openUrlExternally("https://subdl.com/panel/api")
            }
        }
        Item {
            width: parent.width; height: 20
            visible: !page.enteringKey; enabled: !onlineSubs.busy
            SettingsText {
                width: parent.width - keyActions.width - 8; anchors.verticalCenter: parent.verticalCenter
                text: onlineSubs.temporary ? qsTr("Session key") : qsTr("✓  API key saved")
            }
            Row {
                id: keyActions
                anchors.right: parent.right; spacing: 8
                SettingsButton {
                    objectName: "onlineChangeKey"
                    text: qsTr("Change API key…")
                    onClicked: { page.changing = true; apiKey.forceActiveFocus() }
                }
                SettingsButton { objectName: "onlineRemoveKey"; text: qsTr("Remove"); onClicked: onlineSubs.removeKey() }
            }
        }
        SettingsText {
            objectName: "onlineAllowance"
            visible: !!text && !page.enteringKey; secondary: true
            text: onlineSubs.allowance
        }
        NoticeCard { visible: onlineSubs.settingsError && !onlineSubs.keyError; text: onlineSubs.message }
        SettingsText { visible: !onlineSubs.settingsError && !!text; text: onlineSubs.message }
    }
    SettingsText {
        secondary: true
        text: (onlineSubs.temporary || onlineSubs.storageWarning
            ? qsTr("Secure storage is unavailable, so your API key only lasts until you quit Player. ")
            : qsTr("Player keeps your API key in the system credential store. "))
            + qsTr("Searches send the video’s file name or your search text to SubDL. Videos stay on this device.")
    }
    SettingsText {
        secondary: true; textFormat: Text.StyledText; linkColor: ui.accent
        text: qsTr("Set your preferred language and appearance in <a href='subtitles'>Subtitles settings</a>.")
        onLinkActivated: page.styling()
    }
}
