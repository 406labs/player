import QtQuick
import QtQuick.Controls.Basic

PanelPopup {
    id: panel
    property var releases: []
    // Laying out every version takes a while, so older ones follow the newest over the next frames.
    property int built: 3
    Timer {
        interval: 1; repeat: true
        running: panel.opened && panel.built < panel.releases.length
        onTriggered: ++panel.built
    }
    readonly property bool wide: width >= 560
    readonly property int gap: parent && parent.height < 360 ? 8 : 20
    modal: true
    focus: true
    anchors.centerIn: parent
    padding: wide ? 28 : 16
    width: parent ? Math.min(parent.width - 16, 640) : 0
    height: !parent ? 0 : Math.min(parent.height - 16, 720, notes.height + 2 * padding + heading.height + footer.height + 2 * gap)
    background: Rectangle { color: ui.background; border.color: ui.border; radius: 15 }
    onOpened: {
        list.contentY = 0
        list.forceActiveFocus()
    }
    contentItem: Item {
        Text {
            id: heading
            width: parent.width
            text: qsTr("What’s new in Player")
            font.pixelSize: panel.wide ? 20 : 17; font.weight: Font.DemiBold
            color: ui.text; wrapMode: Text.Wrap
            Accessible.role: Accessible.Heading
        }
        Flickable {
            id: list
            objectName: "releaseList"
            anchors { top: heading.bottom; bottom: footer.top; left: parent.left; right: parent.right; topMargin: panel.gap; bottomMargin: panel.gap }
            contentWidth: width; contentHeight: notes.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                id: scrollbar
                policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
            activeFocusOnTab: true
            Accessible.role: Accessible.Document
            Accessible.name: heading.text
            function scrollTo(y) { contentY = Math.max(0, Math.min(contentHeight - height, y)) }
            function reveal(item) {
                const y = item.mapToItem(notes, 0, 0).y
                if (y < contentY) scrollTo(y - 8)
                else if (y + item.height > contentY + height) scrollTo(y + item.height + 8 - height)
            }
            Keys.onUpPressed: scrollTo(contentY - 32)
            Keys.onDownPressed: scrollTo(contentY + 32)
            Keys.onPressed: event => {
                switch (event.key) {
                case Qt.Key_Home: scrollTo(0); break
                case Qt.Key_End: scrollTo(contentHeight); break
                case Qt.Key_PageUp: scrollTo(contentY - height + 24); break
                case Qt.Key_PageDown: scrollTo(contentY + height - 24); break
                default: return
                }
                event.accepted = true
            }
            Column {
                id: notes
                width: list.width - (list.contentHeight > list.height ? scrollbar.width + 4 : 0)
                spacing: 24
                Repeater {
                    model: panel.releases
                    Loader {
                        id: release
                        required property var modelData
                        required property int index
                        width: notes.width
                        active: index < panel.built
                        visible: active
                        sourceComponent: Column {
                            spacing: 8
                            Rectangle { visible: release.index > 0; width: parent.width; height: 1; color: ui.border }
                            Item {
                                width: parent.width
                                height: Math.max(name.height, link.height) + (release.index > 0 ? 16 : 0)
                                Column {
                                    id: name
                                    anchors { left: parent.left; right: link.left; rightMargin: 12; bottom: parent.bottom }
                                    spacing: 2
                                    SettingsText {
                                        title: true; text: release.modelData.version
                                        Accessible.role: Accessible.Heading
                                        Accessible.name: qsTr("Version %1").arg(text)
                                    }
                                    SettingsText {
                                        secondary: true
                                        text: release.modelData.upcoming ? qsTr("%1 · Not installed yet").arg(release.modelData.date) : release.modelData.date
                                    }
                                }
                                SettingsButton {
                                    id: link
                                    objectName: "releaseLink"
                                    anchors { right: parent.right; bottom: parent.bottom }
                                    height: 28
                                    text: qsTr("View on GitHub")
                                    Accessible.role: Accessible.Link
                                    Accessible.name: qsTr("View version %1 on GitHub").arg(release.modelData.version)
                                    onActiveFocusChanged: if (activeFocus) list.reveal(link)
                                    onClicked: Qt.openUrlExternally(release.modelData.url)
                                }
                            }
                            Repeater {
                                model: release.modelData.blocks
                                Item {
                                    id: block
                                    required property var modelData
                                    readonly property bool heading: modelData.type === "heading"
                                    readonly property int indent: modelData.type === "item" ? 16 : 0
                                    width: release.width
                                    height: body.height + body.y
                                    SettingsText { visible: block.indent > 0; width: block.indent; text: "•"; Accessible.ignored: true }
                                    SettingsText {
                                        id: body
                                        x: block.indent; y: block.heading ? 8 : 0
                                        width: parent.width - x
                                        heading: block.heading
                                        text: block.modelData.styled; textFormat: Text.StyledText
                                        font.weight: heading ? Font.Bold : Font.Normal
                                        lineHeight: 18
                                        linkColor: ui.accent
                                        Accessible.role: heading ? Accessible.Heading : Accessible.StaticText
                                        Accessible.name: block.modelData.plain
                                        onLinkActivated: url => Qt.openUrlExternally(url)
                                        HoverHandler { cursorShape: body.hoveredLink ? Qt.PointingHandCursor : undefined }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Item {
            id: footer
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: done.height + panel.gap
            Rectangle { width: parent.width; height: 1; color: ui.border }
            SettingsButton {
                id: done
                objectName: "closeWhatsNew"
                anchors { right: parent.right; bottom: parent.bottom }
                height: 28; horizontalPadding: 14; implicitWidth: implicitContentWidth + 28
                primary: true
                text: qsTr("Done")
                onClicked: panel.close()
            }
        }
    }
}
