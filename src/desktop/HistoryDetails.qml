import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

PanelPopup {
    id: popup
    objectName: "historyDetails"
    property string path: ""
    property bool choosing: false
    readonly property var series: {
        const rev = tvmaze.revision
        return visible && path && tvmaze.enabled ? tvmaze.metadata(path, [], []) : ({})
    }
    readonly property bool matched: !!series.name
    function show(file) {
        path = file
        choosing = false
        search.text = tvmaze.suggestedTitle(file)
        tvmaze.request(file)
        open()
        body.contentItem.contentY = 0
    }
    function browse(url) {
        if (/^https:\/\/(www\.)?tvmaze\.com\//i.test(url)) Qt.openUrlExternally(url)
    }
    onChoosingChanged: body.contentItem.contentY = 0
    Connections {
        target: tvmaze
        function onSettingsChanged() { if (!tvmaze.enabled) popup.close() }
    }
    anchors.centerIn: parent
    width: Math.min(470, parent.width - 24)
    height: Math.min(parent.height - 24, 560)
    modal: true
    focus: true
    padding: 14
    background: Rectangle { color: ui.panel; radius: 14; border.color: ui.track }
    component Caption: Text {
        textFormat: Text.PlainText; font.pixelSize: 13; color: ui.text; wrapMode: Text.Wrap
    }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            Caption {
                Layout.fillWidth: true; font.pixelSize: 17; font.weight: Font.Bold
                text: popup.choosing ? qsTr("Choose Show on TVmaze") : popup.series.name || qsTr("TVmaze")
                maximumLineCount: 1; elide: Text.ElideRight
            }
            CloseButton { objectName: "closeHistoryDetails"; onClicked: popup.close() }
        }
        RowLayout {
            visible: popup.choosing
            Layout.fillWidth: true
            SettingsField {
                id: search
                placeholderText: qsTr("Search by series name")
                Accessible.name: placeholderText
                Layout.fillWidth: true
                Layout.preferredHeight: 26
                onAccepted: if (go.enabled) go.clicked()
            }
            SettingsButton {
                id: go
                text: qsTr("Search")
                enabled: !tvmaze.searching && !!search.text.trim()
                onClicked: tvmaze.search(search.text.trim())
            }
        }
        ScrollView {
            id: body
            Layout.fillWidth: true; Layout.fillHeight: true
            contentWidth: availableWidth; contentHeight: contents.implicitHeight
            clip: true; ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Column {
                id: contents
                width: body.availableWidth - 10; spacing: 12
                Column {
                    visible: !popup.choosing; width: parent.width; spacing: 12
                    Caption {
                        width: parent.width; color: ui.muted; visible: !popup.matched
                        text: qsTr("No match to display yet. You can choose the series manually.")
                    }
                    Row {
                        width: parent.width; spacing: 12; visible: popup.matched
                        Image {
                            id: poster
                            visible: status === Image.Ready
                            source: popup.series.poster || ""
                            width: visible ? 102 : 0; height: 145
                            fillMode: Image.PreserveAspectFit; asynchronous: true
                            sourceSize: Qt.size(102, 145)
                        }
                        Column {
                            width: parent.width - (poster.visible ? poster.width + 12 : 0); spacing: 6
                            Caption {
                                width: parent.width
                                text: [popup.series.year, popup.series.network, popup.series.status].filter(Boolean).join(" · ")
                            }
                            Caption { width: parent.width; color: ui.muted; text: popup.series.genres || "" }
                            Caption { width: parent.width; text: popup.series.rating ? qsTr("Rating %1").arg(popup.series.rating) : "" }
                            Caption {
                                width: parent.width; color: ui.muted
                                text: popup.series.manual ? qsTr("Chosen manually") : qsTr("Automatic match")
                            }
                        }
                    }
                    Caption { width: parent.width; visible: !!text; text: popup.series.summary || "" }
                    Caption { width: parent.width; visible: cast.count > 0; font.weight: Font.Bold; text: qsTr("Cast") }
                    Repeater {
                        id: cast
                        model: popup.series.cast || []
                        Button {
                            id: person
                            required property var modelData
                            width: parent.width; height: 50; padding: 4
                            Accessible.name: modelData.name + " " + (modelData.role || "")
                            onClicked: popup.browse(modelData.url)
                            background: Rectangle { radius: 6; color: person.hovered || person.visualFocus ? ui.field : "transparent" }
                            contentItem: Row {
                                spacing: 10
                                Image {
                                    source: person.modelData.photo || ""; asynchronous: true
                                    width: 34; height: 42; fillMode: Image.PreserveAspectCrop; clip: true
                                    sourceSize: Qt.size(width, height)
                                }
                                Column {
                                    width: parent.width - 44; anchors.verticalCenter: parent.verticalCenter
                                    Caption { width: parent.width; text: person.modelData.name; elide: Text.ElideRight; maximumLineCount: 1 }
                                    Caption { width: parent.width; color: ui.muted; text: person.modelData.role || ""; elide: Text.ElideRight; maximumLineCount: 1 }
                                }
                            }
                        }
                    }
                }
                Column {
                    width: parent.width; visible: popup.choosing; spacing: 6
                    Caption {
                        visible: !!text; width: parent.width; color: ui.muted
                        text: tvmaze.searching ? qsTr("Searching…") : tvmaze.searchError || (!results.count ? qsTr("No shows found.") : "")
                    }
                    Repeater {
                        id: results
                        model: popup.choosing && !tvmaze.searching ? tvmaze.results : []
                        Button {
                            id: result
                            required property var modelData
                            width: parent.width; height: 52; padding: 8
                            Accessible.name: modelData.name + " " + modelData.year
                            background: Rectangle { radius: 7; color: result.hovered || result.visualFocus ? ui.track : ui.field }
                            contentItem: Column {
                                Caption { width: parent.width; text: result.modelData.name; font.weight: Font.Bold; maximumLineCount: 1; elide: Text.ElideRight }
                                Caption { width: parent.width; text: [result.modelData.year, result.modelData.network].filter(Boolean).join(" · "); color: ui.muted; maximumLineCount: 1; elide: Text.ElideRight }
                            }
                            onClicked: { tvmaze.selection(popup.path, modelData.id); popup.close() }
                        }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            SettingsButton {
                text: popup.choosing ? qsTr("Back") : qsTr("Choose Show…")
                onClicked: {
                    popup.choosing = !popup.choosing
                    if (popup.choosing) {
                        search.forceActiveFocus()
                        search.selectAll()
                        if (go.enabled) go.clicked()
                    }
                }
            }
            SettingsButton {
                visible: !popup.choosing && !!popup.series.manual
                text: qsTr("Reset")
                onClicked: { tvmaze.selection(popup.path, 0); popup.close() }
            }
            Item { Layout.fillWidth: true }
            SettingsButton {
                visible: !popup.choosing && !!popup.series.url
                text: qsTr("TVmaze ↗")
                onClicked: popup.browse(popup.series.url)
            }
        }
    }
}
