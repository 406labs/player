import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: home
    objectName: "historyHome"
    required property color accent
    readonly property bool editing: visible && search.activeFocus
    signal playFile(string path)
    signal settingsRequested()
    color: ui.background
    readonly property bool narrow: width < 540
    readonly property int inset: Math.max(12, (width - 880) / 2)
    readonly property var groups: visible ? historyModel.groups : []
    function matches(group, row) {
        return historyModel.matches(group.show + " " + row.title + " " + row.chapter, search.text)
    }
    onVisibleChanged: if (visible) search.clear()
    Component.onCompleted: if (visible) historyModel.refresh()

    component Action: Button {
        id: action
        property bool primary: false
        implicitHeight: 32
        horizontalPadding: 10
        opacity: enabled ? 1 : 0.6
        background: Rectangle {
            radius: 7
            color: action.primary ? home.accent : action.hovered ? ui.track : ui.field
            border.color: action.visualFocus ? "white" : "transparent"
        }
        contentItem: Text {
            text: action.text
            textFormat: Text.PlainText
            font.pixelSize: 12
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: action.primary ? ui.accentInk : ui.text
            elide: Text.ElideRight
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: home.inset
        anchors.rightMargin: home.inset
        anchors.topMargin: home.narrow ? 10 : 24
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: qsTr("History")
                color: ui.text
                font.pixelSize: home.narrow ? 21 : 26
                font.weight: Font.DemiBold
            }
            Action {
                objectName: "clearHistory"
                visible: home.groups.length > 0
                text: home.narrow ? "×" : qsTr("Clear All")
                Accessible.name: qsTr("Clear history")
                onClicked: confirm.open()
            }
            Action {
                objectName: "historySettings"
                text: home.narrow ? "⚙" : qsTr("Settings")
                Accessible.name: qsTr("Settings")
                onClicked: home.settingsRequested()
            }
            Action {
                objectName: "historyOpen"
                text: qsTr("Open File…")
                primary: true
                onClicked: playback.chooseFile()
            }
        }
        TextField {
            id: search
            objectName: "historySearch"
            visible: home.groups.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            placeholderText: qsTr("Search history · words in any order")
            placeholderTextColor: ui.muted
            color: ui.text
            background: Rectangle {
                radius: 7; color: ui.field
                border.color: search.activeFocus ? home.accent : ui.border
            }
            Keys.onEscapePressed: { clear(); focus = false }
        }
        ListView {
            id: cards
            objectName: "historyList"
            Layout.fillHeight: true
            Layout.fillWidth: true
            clip: true
            spacing: 12
            model: home.groups.filter(group => group.history.some(row => home.matches(group, row)))
            ScrollBar.vertical: ScrollBar {}
            Text {
                anchors.centerIn: parent
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                visible: cards.count === 0
                text: home.groups.length ? qsTr("No matching files") : qsTr("Open a file or drop it here to start watching.")
                color: ui.muted
                font.pixelSize: 15
            }
            delegate: Rectangle {
                id: card
                required property var modelData
                readonly property var group: modelData
                readonly property var rows: group.expanded ? group.files
                    : search.text.trim().length ? group.history.filter(row => home.matches(group, row)) : []
                width: cards.width - 8
                height: body.implicitHeight + 24
                radius: 12; color: ui.panel; border.color: ui.border
                Image {
                    id: still
                    objectName: "historyStill"
                    x: 12; y: 12; width: 134; height: 75
                    visible: status === Image.Ready && sourceSize.width > 1
                    source: home.visible && !home.narrow && card.group.available ? card.group.still : ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: false
                }
                ColumnLayout {
                    id: body
                    x: 12; y: 12; width: parent.width - 24
                    spacing: 7
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: still.visible ? 148 : 0
                        Text {
                            Layout.fillWidth: true
                            text: card.group.show
                            textFormat: Text.PlainText
                            font.pixelSize: 19; font.weight: Font.DemiBold
                            color: ui.text; elide: Text.ElideRight
                        }
                        Text { text: card.group.when; color: ui.muted; font.pixelSize: 12 }
                        Action {
                            text: "×"; implicitWidth: 30
                            Accessible.name: qsTr("Remove folder from history")
                            ToolTip.text: Accessible.name; ToolTip.visible: hovered
                            onClicked: historyModel.removeFolder(card.group.folder)
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.leftMargin: still.visible ? 148 : 0
                        text: card.group.title + (card.group.chapter && card.group.chapter.toLowerCase() !== "episode"
                            ? "  ·  " + card.group.chapter : "")
                        textFormat: Text.PlainText
                        font.pixelSize: 14; color: ui.text; elide: Text.ElideMiddle
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.leftMargin: still.visible ? 148 : 0
                        text: card.group.folder + "  ↗"; textFormat: Text.PlainText
                        color: home.accent; font.pixelSize: 12; elide: Text.ElideMiddle
                        Accessible.role: Accessible.Link
                        Accessible.onPressAction: historyModel.reveal(card.group.folder)
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: historyModel.reveal(card.group.folder) }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 4; radius: 2; color: ui.track
                        Rectangle {
                            width: parent.width * card.group.percent / 100
                            height: parent.height; radius: 2; color: home.accent
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: card.group.status + (card.group.percent ? "  ·  " + card.group.percent + "%" : "")
                            + (card.group.bookmarks ? "  ·  " + qsTr("%1 bookmarks").arg(card.group.bookmarks) : "")
                        color: ui.muted; font.pixelSize: 12; elide: Text.ElideRight
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Action {
                            Layout.maximumWidth: body.width - seeFiles.implicitWidth - 8
                            objectName: "continueWatching"
                            primary: true
                            text: card.group.loading ? qsTr("Loading…") : !card.group.available ? qsTr("Unavailable")
                                : !card.group.watched ? qsTr("Continue Watching")
                                : card.group.next ? qsTr("Play Next File") : qsTr("Play Again")
                            enabled: !card.group.loading && card.group.available
                            onClicked: home.playFile(card.group.watched && card.group.next ? card.group.next : card.group.path)
                        }
                        Action {
                            id: seeFiles
                            objectName: "seeFiles"
                            text: card.group.expanded ? qsTr("Hide Files") : qsTr("See Files")
                            onClicked: historyModel.expand(card.group.folder, !card.group.expanded)
                        }
                    }
                    Text {
                        visible: card.group.expanded && !card.group.readable && !card.group.loading
                        text: qsTr("Folder unavailable"); color: "#e2cba8"
                    }
                    ListView {
                        id: fileList
                        visible: count > 0
                        clip: true
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(count * 50, Math.max(100, cards.height - 220))
                        model: card.rows
                        ScrollBar.vertical: ScrollBar {}
                        delegate: RowLayout {
                            id: file
                            required property var modelData
                            width: fileList.width - 8; height: 50
                            ItemDelegate {
                                id: fileButton
                                Layout.fillWidth: true
                                enabled: file.modelData.available
                                Accessible.name: file.modelData.name
                                background: Rectangle {
                                    color: fileButton.hovered || fileButton.visualFocus ? ui.track : ui.field
                                    radius: 6
                                }
                                contentItem: Column {
                                    Text {
                                        text: file.modelData.name; textFormat: Text.PlainText
                                        width: parent.width; color: home.accent; elide: Text.ElideMiddle
                                        font.pixelSize: 13
                                    }
                                    Text {
                                        text: file.modelData.available ? file.modelData.status
                                            + (file.modelData.percent ? "  ·  " + file.modelData.percent + "%" : "")
                                            : qsTr("Unavailable")
                                        color: ui.muted; font.pixelSize: 11
                                    }
                                }
                                onClicked: home.playFile(file.modelData.path)
                            }
                            Action {
                                visible: file.modelData.recent
                                text: "×"; implicitWidth: 30
                                Accessible.name: qsTr("Remove file from history")
                                ToolTip.text: Accessible.name; ToolTip.visible: hovered
                                onClicked: historyModel.removeFile(file.modelData.path)
                            }
                        }
                    }
                }
            }
        }
    }
    Dialog {
        id: confirm
        anchors.centerIn: parent
        width: Math.min(350, home.width - 24)
        implicitHeight: 165
        modal: true
        title: qsTr("Clear history?")
        standardButtons: Dialog.Cancel | Dialog.Ok
        contentItem: Label {
            wrapMode: Text.Wrap
            text: qsTr("Your files, bookmarks and playback positions will be kept.")
        }
        onAccepted: historyModel.clear()
    }
}
