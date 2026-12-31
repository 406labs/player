import QtQuick
import QtQuick.Controls.Basic

PanelPopup {
    id: tools
    required property color accent
    required property bool transcriptEnabled
    signal downloadRequested()
    signal creationRequested()
    signal creationSaveRequested()
    signal syncRequested(bool visual)
    signal audioSyncRequested()
    property string page: ""
    readonly property bool audio: page === "audio"
    readonly property bool tracks: audio || page === "cc"
    readonly property real delay: audio ? playback.audioDelay : playback.subtitleDelay
    function show(name) {
        page = name
        scroll.contentItem.contentY = 0
        open()
    }

    padding: 8
    focus: true
    width: page === "volume" ? 220 : 266
    height: Math.min(parent.height - 20, content.height + padding * 2)
    background: Rectangle { color: ui.panel; border.color: ui.border; radius: 10 }
    component ActionRow: ItemDelegate {
        width: content.width
        height: 32
        leftPadding: 10
        rightPadding: 10
        opacity: enabled ? 1 : 0.46
        Accessible.name: text
        background: Rectangle {
            radius: 5
            color: parent.down || parent.hovered || parent.visualFocus ? ui.track : "transparent"
        }
        contentItem: Text {
            color: parent.highlighted ? tools.accent : ui.text
            font.pixelSize: 13
            text: (parent.highlighted ? "✓  " : "") + parent.text
            textFormat: Text.PlainText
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
                ActionRow { visible: ui.layout.volume; text: qsTr("Volume…"); onClicked: tools.show("volume") }
                ActionRow { visible: ui.layout.audio; text: qsTr("Audio tracks…"); enabled: playback.audioTracks.length > 0; onClicked: tools.show("audio") }
                ActionRow { visible: ui.layout.cc; text: qsTr("Subtitles…"); onClicked: tools.show("cc") }
                ActionRow {
                    objectName: "compactAction"
                    visible: ui.layout.pip; enabled: playback.hasVideo || playback.audioOnly
                    text: playback.audioOnly ? qsTr("Mini player") : qsTr("Picture in picture")
                    onClicked: { tools.close(); shell.toggleCompact() }
                }
                ActionRow { visible: ui.layout.full; text: qsTr("Full screen"); onClicked: { tools.close(); shell.toggleFullscreen() } }
            }
            Column {
                visible: tools.page === "volume"
                Item {
                    width: content.width; height: 26
                    Text { x: 8; y: 5; text: qsTr("Volume"); font.bold: true; font.pixelSize: 12; color: ui.text }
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
                            color: ui.track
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
                            color: level.pressed ? ui.ink : tools.accent
                            border.color: level.visualFocus ? ui.ink : "transparent"
                        }
                        onMoved: playback.volume = value
                    }
                }
            }
            Column {
                visible: tools.page === "second"
                Item {
                    width: content.width; height: 26
                    Text { x: 8; y: 5; text: qsTr("Second subtitle, shown at the top"); font.bold: true; font.pixelSize: 12; color: ui.text }
                }
                ActionRow {
                    objectName: "secondOff"
                    text: qsTr("Off")
                    highlighted: playback.secondSubtitleId === 0
                    onClicked: { tools.close(); playback.chooseSecondTrack(0) }
                }
                Repeater {
                    model: tools.page === "second" ? playback.subtitleTracks : []
                    ActionRow {
                        required property var modelData
                        objectName: "second" + modelData.trackId
                        // The main track can't be the second one too.
                        visible: !modelData.selected
                        text: modelData.label
                        highlighted: modelData.secondary
                        onClicked: { tools.close(); playback.chooseSecondTrack(modelData.trackId) }
                    }
                }
            }
            Column {
                visible: tools.tracks
                ActionRow {
                    objectName: "subtitlesOff"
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
                        onClicked: { tools.close(); playback.chooseTrack(tools.audio, modelData.trackId) }
                    }
                }
                // Only a file with another track to show has the choice.
                ActionRow {
                    objectName: "secondSubtitle"
                    readonly property var shown: playback.subtitleTracks.find(item => item.secondary)
                    visible: !tools.audio && playback.subtitleTracks.length > 1
                    text: qsTr("Second subtitle: %1").arg(shown ? shown.label : qsTr("Off")) + "  ›"
                    onClicked: tools.show("second")
                }
                // Right under the tracks, where the missing language would be.
                ActionRow {
                    objectName: "createInPicker"
                    visible: !tools.audio && playback.hasVideo
                    text: creation.suggestion ? qsTr("Create %1 subtitles…").arg(creation.suggestion) : qsTr("Create subtitles…")
                    onClicked: { tools.close(); tools.creationRequested() }
                }
                ActionRow {
                    objectName: "saveCreated"
                    readonly property bool unsaved: (!!subtitleTranslation.resultPath && !subtitleTranslation.saved) ||
                                                    (!!transcription.resultPath && !transcription.saved)
                    visible: !tools.audio && unsaved && !creation.busy
                    text: qsTr("Save created subtitles…")
                    onClicked: { tools.close(); tools.creationSaveRequested() }
                }
                ActionRow {
                    visible: !tools.audio
                    text: qsTr("Open subtitle file…")
                    onClicked: { tools.close(); playback.chooseSubtitles() }
                }
                ActionRow {
                    visible: !tools.audio
                    text: qsTr("Find subtitles online…")
                    onClicked: { tools.close(); tools.downloadRequested() }
                }
                ActionRow {
                    visible: !tools.audio && tools.transcriptEnabled
                    text: qsTr("Subtitle timing…")
                    onClicked: { tools.close(); tools.syncRequested(false) }
                }
                ActionRow {
                    visible: !tools.audio
                    text: qsTr("Visual sync…")
                    onClicked: { tools.close(); tools.syncRequested(true) }
                }
                ActionRow {
                    objectName: "openAudioSync"
                    visible: tools.audio; enabled: playback.hasVideo
                    text: qsTr("Audio sync…")
                    onClicked: { tools.close(); tools.audioSyncRequested() }
                }
                Rectangle { width: content.width; height: 1; color: ui.border }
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
