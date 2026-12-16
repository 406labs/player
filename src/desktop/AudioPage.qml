import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Window
import PlayerPrototype 1.0

Column {
    id: page
    readonly property bool compact: Window.height < 600
    spacing: compact ? 8 : 20
    SettingsText { title: true; text: qsTr("Audio") }
    DefaultPlayerCard { forAudio: true }
    SettingsCard {
        spacing: page.compact ? 8 : 12
        Row {
            width: parent.width; spacing: 12
            SettingsText { id: visualizerTitle; width: implicitWidth; heading: true; text: qsTr("Audio visualizer") }
            SettingsText {
                width: parent.width - visualizerTitle.width - parent.spacing
                secondary: true; horizontalAlignment: Text.AlignRight
                text: qsTr("Applies immediately to audio-only files.")
            }
        }
        Grid {
            id: choices
            columns: 2
            width: parent.width; spacing: page.compact ? 8 : 10
            component VisualizerChoice: Button {
                id: option
                required property string key
                objectName: "visualizer_" + key
                readonly property bool chosen: prefs.audioView === key
                width: (choices.width - choices.spacing) / choices.columns
                height: preview.height + (page.compact ? 8 : 37)
                padding: 4
                Accessible.checked: chosen
                onClicked: prefs.audioView = key
                background: Rectangle {
                    radius: 8
                    color: option.hovered || option.chosen ? ui.field : "transparent"
                    border.color: option.visualFocus ? ui.ink : option.chosen ? ui.accent : ui.border
                    border.width: option.chosen ? 2 : 1
                }
                contentItem: Grid {
                    // Put labels beside the previews in short windows so both rows fit.
                    columns: page.compact ? 2 : 1
                    verticalItemAlignment: Grid.AlignVCenter
                    spacing: 6
                    AudioVisualizer {
                        id: preview
                        width: page.compact ? Math.round(parent.width * .56) : parent.width
                        height: page.compact ? 58 : Math.round(Math.min(width * 9 / 16, page.Window.height * .21))
                        style: option.key
                        intensity: prefs.audioIntensity
                        title: qsTr("Daybreak")
                    }
                    Text {
                        width: page.compact ? parent.width - preview.width - parent.spacing : parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: option.text; color: ui.text; font.pixelSize: 13
                        font.weight: option.chosen ? Font.Bold : Font.Medium
                    }
                }
            }
            VisualizerChoice { key: "horizon"; text: qsTr("Horizon") }
            VisualizerChoice { key: "mixtape"; text: qsTr("Mixtape") }
            VisualizerChoice { key: "orbit"; text: qsTr("Orbit") }
            VisualizerChoice { key: "jellyfish"; text: qsTr("Jellyfish") }
        }
        Item {
            width: parent.width; height: intensity.height
            SettingsText {
                width: parent.width - intensity.width - 12
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Visualizer intensity")
            }
            SettingsSegments {
                id: intensity
                objectName: "visualizerIntensity"
                readonly property var keys: ["gentle", "normal", "intense"]
                anchors.right: parent.right
                label: qsTr("Visualizer intensity")
                options: [qsTr("Gentle"), qsTr("Normal"), qsTr("Intense")]
                current: keys.indexOf(prefs.audioIntensity)
                onChosen: index => prefs.audioIntensity = keys[index]
            }
        }
    }
}
