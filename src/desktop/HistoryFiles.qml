import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Column {
    id: files
    required property var group
    required property var rows
    required property Flickable viewport
    signal options(var entry)
    visible: group.expanded || rows.length > 0
    spacing: 6
    bottomPadding: 10
    Rectangle { width: parent.width; height: 1; color: ui.border }
    Text {
        visible: files.group.expanded; leftPadding: 12; height: 20
        font.pixelSize: 12; font.weight: Font.DemiBold; color: ui.muted
        verticalAlignment: Text.AlignVCenter
        text: files.group.loading ? qsTr("Loading folder…")
            : !files.group.readable ? qsTr("Folder unavailable")
            : qsTr("Folder files   %1").arg(files.rows.length)
    }
    // Reserve the full folder height, but only create rows near the viewport.
    Item {
        id: extent
        x: 10; width: parent.width - 20; height: files.rows.length * 36
        ListView {
            id: list
            objectName: "historyFiles"
            width: parent.width; height: Math.min(parent.height, files.viewport.height)
            y: Math.max(0, Math.min(parent.height - height,
                files.viewport.contentY - files.parent.y - files.y - extent.y))
            contentY: y
            interactive: false; keyNavigationEnabled: false; clip: true
            model: files.rows
            delegate: Rectangle {
                id: file
                required property var modelData
                readonly property bool latest: modelData.path === files.group.path
                width: list.width; height: 36
                radius: 6
                color: open.hovered || more.hovered || open.visualFocus ? ui.field
                    : latest ? Qt.rgba(ui.accent.r, ui.accent.g, ui.accent.b, .08) : "transparent"
                TapHandler { acceptedButtons: Qt.RightButton; onTapped: files.options(file.modelData) }
                ItemDelegate {
                    id: open
                    objectName: "historyFile"
                    width: parent.width - more.width; height: parent.height
                    horizontalPadding: 8; verticalPadding: 0
                    enabled: file.modelData.available
                    Accessible.name: file.modelData.name
                    ToolTip.text: file.modelData.name; ToolTip.visible: hovered; ToolTip.delay: 600
                    background: Item {}
                    contentItem: RowLayout {
                        spacing: 8
                        Item {
                            implicitWidth: 16; implicitHeight: 16
                            HistoryGlyph {
                                anchors.fill: parent
                                symbol: !open.enabled ? "warning" : file.modelData.watched ? "finished" : file.modelData.percent ? "play" : "unplayed"
                                ink: file.latest ? ui.accent : ui.muted
                            }
                        }
                        Text {
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                            text: file.modelData.show === files.group.show ? file.modelData.title : file.modelData.name
                            color: open.enabled ? ui.text : ui.muted; textFormat: Text.PlainText
                            elide: Text.ElideMiddle; font.pixelSize: 13; font.weight: file.latest ? Font.DemiBold : Font.Normal
                        }
                        Text {
                            visible: file.latest && list.width > 500
                            text: qsTr("Last played"); color: ui.muted; font.pixelSize: 11
                        }
                        Row {
                            visible: !!file.modelData.bookmarks
                            spacing: 3
                            Glyph { width: 12; height: 12; symbol: "bookmark"; ink: ui.muted }
                            Text { text: file.modelData.bookmarks || ""; color: ui.muted; font.pixelSize: 11 }
                        }
                        Rectangle {
                            visible: list.width > 420 && file.modelData.percent > 0 && !file.modelData.watched
                            implicitWidth: 54; implicitHeight: 4; radius: 2; color: ui.border
                            Rectangle { height: 4; width: parent.width * file.modelData.percent / 100; color: ui.accent; radius: 2 }
                        }
                        Text {
                            text: !open.enabled ? qsTr("Unavailable")
                                : file.modelData.percent > 0 && !file.modelData.watched ? file.modelData.percent + "%"
                                : file.modelData.when || (file.modelData.watched ? qsTr("Watched") : "")
                            color: ui.muted; font.pixelSize: 11; elide: Text.ElideRight
                            Layout.maximumWidth: Math.min(146, list.width / 3)
                        }
                    }
                    onClicked: playback.open(file.modelData.path)
                }
                Button {
                    id: more
                    objectName: "historyFileMenu"
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: 28; height: 28; padding: 5
                    Accessible.name: qsTr("Options for %1").arg(file.modelData.name)
                    background: Rectangle { radius: 6; color: more.visualFocus || more.hovered ? ui.track : "transparent" }
                    contentItem: HistoryGlyph { symbol: "more" }
                    onClicked: files.options(file.modelData)
                }
            }
        }
    }
}
