import QtQuick

Rectangle {
    id: audio
    color: ui.background
    visible: playback.loaded && !playback.hasVideo && playback.audioTracks.length > 0
    readonly property string stateLabel: playback.paused ? qsTr("Paused") : qsTr("Now playing")
    readonly property var track: playback.audioTracks.find(t => t.selected)
    Accessible.role: Accessible.StaticText
    Accessible.name: stateLabel + " · " + playback.title

    Column {
        anchors.centerIn: parent
        width: Math.max(0, Math.min(560, parent.width - 48))
        spacing: audio.height < 160 ? 6 : 12
        // A playback indicator, not a level meter. Use the existing media clock
        // so the bars stop on pause or buffering without running a second timer.
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 5
            height: Math.min(68, audio.height / 5)
            visible: audio.height >= 116
            Repeater {
                model: 9
                Rectangle {
                    required property int index
                    anchors.verticalCenter: parent.verticalCenter
                    width: 5; radius: width / 2
                    color: ui.accent
                    height: audio.visible && !playback.paused
                        ? 6 + (parent.height - 6) * Math.sin((index + 1) * Math.PI / 10)
                            * (.57 + .43 * Math.sin(playback.position * 7 + index * 2.3))
                        : 6
                    Behavior on height { NumberAnimation { duration: 100 } }
                }
            }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: audio.stateLabel
            color: ui.muted; font.pixelSize: 13; font.weight: Font.DemiBold
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: playback.title.replace(/\.[^.]+$/, "")
            textFormat: Text.PlainText
            color: ui.text; font.pixelSize: width < 360 ? 18 : 26; font.weight: Font.Bold
            elide: Text.ElideMiddle
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            visible: audio.height >= 180 && text.length > 0
            text: audio.track ? [audio.track.title, audio.track.lang, audio.track.codec.toUpperCase()].filter(Boolean).join("  ·  ") : ""
            textFormat: Text.PlainText
            color: ui.muted; font.pixelSize: 13; elide: Text.ElideRight
        }
    }
}
