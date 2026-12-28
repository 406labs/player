import QtQuick

Rectangle {
    id: notice
    property string title
    required property string text
    // Worth knowing before going on, but nothing is wrong.
    property bool caution: false
    // A button for what someone can do about it.
    property string action
    signal acted()
    readonly property color warning: caution ? (ui.dark ? "#ffc266" : "#7d4a00") : (ui.dark ? "#ff928b" : "#a42319")
    width: parent.width
    implicitHeight: copy.implicitHeight + 22
    radius: 8
    color: Qt.tint(ui.background, Qt.rgba(warning.r, warning.g, warning.b, 0.10))
    border.color: Qt.rgba(warning.r, warning.g, warning.b, 0.5)
    Accessible.role: Accessible.AlertMessage
    Accessible.name: title ? title + ". " + text : text
    HistoryGlyph {
        x: 12; y: 11; width: 18; height: 18
        symbol: "warning"; ink: notice.warning
    }
    Column {
        id: copy
        x: 40; y: 11; width: parent.width - x - 12; spacing: 4
        SettingsText {
            visible: !!text; heading: true; color: notice.warning
            text: notice.title
        }
        SettingsText { text: notice.text; heading: !notice.title }
        Item { visible: act.visible; width: 1; height: 1 }
        SettingsButton {
            id: act
            objectName: notice.objectName + "Action"
            visible: !!notice.action
            height: 26; text: notice.action
            onClicked: notice.acted()
        }
    }
}
