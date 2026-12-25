import QtQuick
import QtQuick.Controls.Basic

Column {
    id: page
    signal styling()
    property bool changing: false
    property bool savingPassword: false
    readonly property bool enteringKey: changing || !onlineSubs.configured
    // Settings stays open on a click outside while a key or sign-in is typed or a key is being checked.
    readonly property bool unsaved: apiKey.text.length > 0 || password.text.length > 0 || onlineSubs.checkingKey ||
        (username.visible && username.text !== onlineSubs.username)
    spacing: 14
    Component.onCompleted: onlineSubs.initialize()
    Component.onDestruction: {
        onlineSubs.cancelKeyCheck()
        onlineSubs.cancelLogin()
    }
    Connections {
        target: onlineSubs
        function onCredentialsSaved() {
            page.changing = false
            page.savingPassword = false
            remember.checked = false
            apiKey.clear()
            password.clear()
            username.text = onlineSubs.username
        }
    }
    SettingsText { title: true; text: qsTr("OpenSubtitles") }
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
        Row {
            spacing: 8
            SettingsText {
                objectName: "credentialsHeading"
                width: implicitWidth; anchors.verticalCenter: parent.verticalCenter
                heading: true; text: qsTr("Credentials")
            }
            SettingsButton {
                objectName: "credentialsHelp"
                anchors.verticalCenter: parent.verticalCenter
                width: 18; height: 18; horizontalPadding: 0
                text: "?"; Accessible.name: qsTr("About OpenSubtitles limits")
                onClicked: help.visible = !help.visible
            }
        }
        SettingsText {
            id: help
            visible: false; secondary: true
            text: qsTr("The API key identifies your app. Optional sign-in lets you use your account’s download allowance. Searching and using a cached copy are free. Requesting a new download link counts against your daily allowance even if the file transfer fails.")
        }
        OpenSubtitlesAlert {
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
                    objectName: "openSubtitlesKey"
                    width: parent.width - save.width - 8 - (cancel.visible ? cancel.width + 8 : 0)
                    placeholderText: qsTr("Application API key"); Accessible.name: placeholderText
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
            OpenSubtitlesAlert {
                objectName: "onlineKeyError"
                visible: onlineSubs.keyError
                text: onlineSubs.message
            }
            SettingsText {
                textFormat: Text.StyledText; linkColor: ui.accent
                text: qsTr("<a href='key'>Get an API key from OpenSubtitles…</a>")
                onLinkActivated: Qt.openUrlExternally("https://www.opensubtitles.com/consumers")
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
                    onClicked: { page.savingPassword = false; password.clear(); page.changing = true; apiKey.forceActiveFocus() }
                }
                SettingsButton { text: qsTr("Remove"); onClicked: onlineSubs.removeKey() }
            }
        }
        Rectangle {
            objectName: "credentialsDivider"
            width: parent.width; height: 1; color: ui.border
        }
        Item {
            visible: onlineSubs.signedIn; enabled: !onlineSubs.busy && !page.changing
            width: parent.width; height: 20
            SettingsText {
                anchors.verticalCenter: parent.verticalCenter; width: parent.width - signOut.width - 8
                text: qsTr("Signed in as %1").arg(onlineSubs.username)
                maximumLineCount: 1; elide: Text.ElideRight
            }
            SettingsButton { id: signOut; anchors.right: parent.right; text: qsTr("Sign out"); onClicked: onlineSubs.signOut() }
        }
        Row {
            visible: onlineSubs.signedIn && !page.enteringKey && !page.savingPassword
            enabled: !onlineSubs.busy
            width: parent.width; spacing: 8
            SettingsButton {
                id: managePassword
                objectName: "onlineManagePassword"
                enabled: !onlineSubs.storageWarning
                text: onlineSubs.passwordSaved ? qsTr("Forget password") : qsTr("Remember password…")
                onClicked: {
                    if (onlineSubs.passwordSaved) onlineSubs.forgetPassword()
                    else { page.savingPassword = true; password.forceActiveFocus() }
                }
            }
            SettingsText {
                width: parent.width - managePassword.width - 8
                secondary: true
                text: onlineSubs.passwordSaved ? qsTr("Automatic sign-in is on.") : qsTr("Automatic sign-in is off.")
            }
        }
        Column {
            visible: !onlineSubs.signedIn || page.savingPassword; enabled: !onlineSubs.busy
            width: parent.width; spacing: 16
            SettingsText {
                secondary: true
                text: page.savingPassword ? qsTr("Enter your password once to sign in automatically when your session expires.")
                    : onlineSubs.needsSignIn ? qsTr("Sign in again to use your account’s download allowance.")
                                             : qsTr("Optional account login increases your download allowance.")
            }
            SettingsField {
                id: username
                visible: !page.savingPassword
                objectName: "onlineUsername"
                text: onlineSubs.username
                placeholderText: qsTr("OpenSubtitles username"); Accessible.name: placeholderText
                onAccepted: password.forceActiveFocus()
            }
            SettingsField {
                id: password
                objectName: "onlinePassword"
                placeholderText: qsTr("Password"); Accessible.name: placeholderText
                echoMode: TextInput.Password
                onAccepted: if (login.enabled) login.clicked()
            }
            SettingsCheck {
                id: remember
                objectName: "onlineRemember"
                enabled: !onlineSubs.storageWarning
                visible: !page.savingPassword && !page.enteringKey
                text: onlineSubs.rememberLabel
            }
            Row {
                spacing: 8
                SettingsButton {
                    id: login
                    objectName: "onlineLogin"
                    primary: onlineSubs.needsSignIn || page.savingPassword
                    text: page.savingPassword ? qsTr("Save password") : onlineSubs.needsSignIn ? qsTr("Sign in again") : qsTr("Sign in")
                    enabled: !page.enteringKey && (page.savingPassword || username.text.trim().length > 0) && password.text.length > 0
                    onClicked: {
                        onlineSubs.signIn(page.savingPassword ? onlineSubs.username : username.text,
                                          password.text, page.savingPassword || remember.checked)
                        password.clear()
                    }
                }
                SettingsButton {
                    visible: page.savingPassword
                    text: qsTr("Cancel")
                    onClicked: { page.savingPassword = false; password.clear() }
                }
                SettingsButton {
                    visible: onlineSubs.needsSignIn && !page.enteringKey
                    text: qsTr("Continue without account")
                    onClicked: onlineSubs.signOut()
                }
                SettingsText {
                    visible: page.enteringKey; width: implicitWidth
                    text: qsTr("Save your API key first.")
                }
            }
        }
        OpenSubtitlesAlert { visible: onlineSubs.settingsError && !onlineSubs.keyError; text: onlineSubs.message }
        SettingsText { visible: !onlineSubs.settingsError && !!text; text: onlineSubs.message }
    }
    SettingsText {
        secondary: true
        text: (onlineSubs.temporary || onlineSubs.storageWarning
            ? qsTr("Secure storage is unavailable. Your API key and login token will only last for this session. ")
            : qsTr("Player uses the system credential store for API keys and login tokens. "))
            + qsTr("Remember password enables automatic sign-in when a session expires. Searches send a file fingerprint or your search text to OpenSubtitles. Videos stay on this device.")
    }
    SettingsText {
        secondary: true; textFormat: Text.StyledText; linkColor: ui.accent
        text: qsTr("Set your preferred language and appearance in <a href='subtitles'>Subtitles settings</a>.")
        onLinkActivated: page.styling()
    }
}
