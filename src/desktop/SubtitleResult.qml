import QtQuick

SettingsCard {
    id: card
    required property var service
    required property string saveName
    visible: !!card.service.resultPath && !card.service.busy
    spacing: 8
    SettingsText { heading: true; text: card.service.resultTitle }
    SettingsText {
        text: card.service.saved ? qsTr("Saved to %1").arg(card.service.resultPath)
             : qsTr("Available in this video’s subtitle picker.")
        secondary: true; maximumLineCount: 2; elide: Text.ElideMiddle
    }
    SettingsText { visible: !!text; text: card.service.busy ? "" : card.service.status }
    SettingsText { objectName: card.saveName + "Error"; visible: !!text; text: card.service.error }
    Flow {
        width: parent.width; spacing: 6
        visible: !card.service.saved
        SettingsButton {
            objectName: card.saveName
            text: qsTr("Save beside video"); height: 26
            onClicked: card.service.saveBeside()
        }
        SettingsButton {
            text: qsTr("Choose folder…"); height: 26
            onClicked: {
                const folder = shell.chooseSubtitleFolder()
                if (folder.toString()) card.service.saveTo(folder)
            }
        }
    }
}
