import QtQuick
import QtQuick.Controls.Basic

Popup {
    id: tools
    required property color accent
    property string page: ""
    readonly property bool audio: page === "audio"
    readonly property bool tracks: audio || page === "cc"
    readonly property real delay: audio ? playback.audioDelay : playback.subtitleDelay
    function show(name) {
        page = name
        scroll.contentItem.contentY = 0
        open()
    }
    function cycle(isAudio) {
        const items = isAudio ? playback.audioTracks : playback.subtitleTracks
        if (!items.length) return
        const i = items.findIndex(item => item.selected)
        const next = !isAudio && !playback.subtitles ? 0 : i + 1
        playback.chooseTrack(isAudio, next === items.length && !isAudio ? 0 : items[next % items.length].trackId)
    }

    padding: 8
    focus: true
    width: page === "volume" ? 220 : 266
    height: Math.min(parent.height - 20, content.height + padding * 2)
    background: Rectangle { color: "#1a252b"; border.color: "#42535c"; radius: 10 }
    component ActionRow: ItemDelegate {
        width: content.width
        height: 32
        leftPadding: 10
        rightPadding: 10
        opacity: enabled ? 1 : 0.46
        Accessible.name: text
        background: Rectangle {
            radius: 5
            color: parent.down || parent.hovered || parent.visualFocus ? "#364950" : "transparent"
        }
        contentItem: Text {
            color: parent.highlighted ? tools.accent : "#e6eef0"
            font.pixelSize: 13
            text: (parent.highlighted ? "✓  " : "") + parent.text
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }
    contentItem: ScrollView {
        id: scroll
        clip: true
        contentWidth: availableWidth
        contentHeight: content.height
        Column {
            id: content
            width: tools.availableWidth
            Column {
                visible: tools.page === "more"
                ActionRow { text: qsTr("Volume…"); onClicked: tools.show("volume") }
                ActionRow { text: qsTr("Audio tracks…"); enabled: playback.audioTracks.length > 0; onClicked: tools.show("audio") }
                ActionRow { text: qsTr("Subtitles…"); onClicked: tools.show("cc") }
                ActionRow { text: qsTr("Picture in picture"); onClicked: { tools.close(); shell.togglePip() } }
                ActionRow { text: qsTr("Full screen"); onClicked: { tools.close(); shell.toggleFullscreen() } }
            }
            Column {
                visible: tools.page === "volume"
                Item {
                    width: content.width; height: 26
                    Text { x: 8; y: 5; text: qsTr("Volume"); font.bold: true; font.pixelSize: 12; color: "#eff5f7" }
                    Text {
                        anchors { right: parent.right; rightMargin: 8 }
                        y: 5; text: playback.volume + "%"; font.pixelSize: 12; color: tools.accent
                    }
                }
                Row {
                    IconButton {
                        objectName: "mute"
                        symbol: playback.volume ? "volume" : "muted"
                        label: playback.volume ? qsTr("Mute") : qsTr("Unmute")
                        onClicked: playback.toggleMute()
                    }
                    Slider {
                        id: level
                        objectName: "volumeSlider"
                        width: content.width - 36; height: 32
                        Accessible.name: qsTr("Volume level")
                        from: 0; to: 100; stepSize: 1; value: playback.volume
                        padding: 6
                        background: Rectangle {
                            x: level.leftPadding
                            y: (level.height - height) / 2
                            width: level.availableWidth; height: 5; radius: 2.5
                            color: "#46555c"
                            Rectangle {
                                width: parent.width * level.visualPosition; height: parent.height
                                radius: 2.5; color: tools.accent
                            }
                        }
                        handle: Rectangle {
                            objectName: "volumeThumb"
                            x: level.leftPadding + level.visualPosition * (level.availableWidth - width)
                            y: (level.height - height) / 2
                            width: 12; height: 12; radius: 6
                            color: level.pressed ? "#fff" : tools.accent
                            border.color: level.visualFocus ? "#fff" : "transparent"
                        }
                        onMoved: playback.volume = value
                    }
                }
            }
            Column {
                visible: tools.tracks
                ActionRow {
                    visible: !tools.audio
                    text: qsTr("Subtitles off")
                    highlighted: !playback.subtitles || !playback.subtitleTracks.some(item => item.selected)
                    onClicked: { playback.chooseTrack(false, 0); tools.close() }
                }
                Repeater {
                    model: tools.audio ? playback.audioTracks : playback.subtitleTracks
                    ActionRow {
                        required property var modelData
                        objectName: "track" + modelData.trackId
                        text: modelData.label
                        highlighted: modelData.selected && (tools.audio || playback.subtitles)
                        onClicked: { playback.chooseTrack(tools.audio, modelData.trackId); tools.close() }
                    }
                }
                ActionRow {
                    visible: !tools.audio
                    text: qsTr("Open subtitle file…")
                    onClicked: { tools.close(); playback.chooseSubtitles() }
                }
                Rectangle { width: content.width; height: 1; color: "#38464b" }
                ActionRow {
                    enabled: tools.delay !== 0
                    text: qsTr("Reset timing (%1 s)").arg(tools.delay.toFixed(2))
                    onClicked: playback.setDelay(tools.audio, 0)
                }
                ActionRow { text: qsTr("Earlier by 0.1 s"); onClicked: playback.setDelay(tools.audio, tools.delay - 0.1) }
                ActionRow { text: qsTr("Later by 0.1 s"); onClicked: playback.setDelay(tools.audio, tools.delay + 0.1) }
            }
        }
    }
}
