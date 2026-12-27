import QtQuick

// Ends a Settings tab: resets that tab's options and says what that covers.
Column {
    id: footer
    required property string text
    required property string note
    signal restored()
    width: parent.width; spacing: 8
    SettingsButton {
        objectName: footer.objectName + "Button"
        // Settings also scrolls to the note when the keyboard reaches the button.
        readonly property Item revealed: footer
        height: 25; text: footer.text
        Accessible.description: footer.note
        onClicked: footer.restored()
    }
    SettingsText { secondary: true; text: footer.note }
}
