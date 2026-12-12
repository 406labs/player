import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: panel
    required property color accent
    color: "#f0182227"
    border.color: "#38464b"
    radius: 10
    width: Math.min(310, parent.width - 20)
    Text {
        anchors { left: parent.left; leftMargin: 14; top: parent.top; topMargin: 14 }
        text: qsTr("Episodes")
        font.bold: true; font.pixelSize: 14; color: "#eff5f7"
    }
    Text {
        anchors { right: parent.right; rightMargin: 14; top: parent.top; topMargin: 15 }
        text: (playback.episode + 1) + " / " + playback.episodes.length
        font.pixelSize: 12; color: panel.accent
    }
    ListView {
        id: list
        objectName: "episodeList"
        anchors { fill: parent; margins: 6; topMargin: 43; bottomMargin: 42 }
        clip: true
        model: playback.episodes
        currentIndex: playback.episode
        ScrollBar.vertical: ScrollBar {}
        onVisibleChanged: if (visible) positionViewAtIndex(currentIndex, ListView.Contain)
        delegate: ItemDelegate {
            required property int index
            required property string modelData
            width: list.width; height: 36
            Accessible.name: modelData
            highlighted: index === playback.episode
            background: Rectangle {
                radius: 6
                color: parent.highlighted ? "#354952" : parent.hovered || parent.visualFocus ? "#29373d" : "transparent"
            }
            contentItem: Text {
                text: parent.modelData; font.pixelSize: 13
                font.weight: parent.highlighted ? Font.DemiBold : Font.Normal
                color: parent.highlighted ? panel.accent : "#e3ecef"
                verticalAlignment: Text.AlignVCenter; elide: Text.ElideMiddle
            }
            onClicked: playback.openEpisode(index)
        }
    }
    Button {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 7 }
        height: 30
        text: qsTr("Open file…")
        palette.button: "#30434b"
        palette.buttonText: panel.accent
        onClicked: playback.chooseFile()
    }
}
