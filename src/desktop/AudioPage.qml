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
        Item {
            width: parent.width; height: colors.height
            SettingsText {
                anchors { left: parent.left; right: colors.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                heading: true; wrapMode: Text.NoWrap; elide: Text.ElideRight
                text: qsTr("Visualizer")
            }
            SettingsSegments {
                id: colors
                objectName: "audioColors"
                readonly property var keys: ["original", "artwork", "theme"]
                anchors.right: parent.right
                label: qsTr("Visualizer colors")
                options: [qsTr("Original"), qsTr("Album artwork"), qsTr("App theme")]
                current: keys.indexOf(prefs.audioColors)
                onChosen: index => prefs.audioColors = keys[index]
            }
        }
        SettingsText {
            visible: !page.compact
            secondary: true
            text: [qsTr("Each visualizer uses its own colors."),
                   qsTr("Colors come from the current track’s cover. Tracks without one keep the original colors."),
                   qsTr("Colors follow the background and accent of your theme.")][colors.current]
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
                        width: page.compact ? Math.round(parent.width * .56) : Math.floor(parent.width)
                        height: page.compact ? 58 : Math.round(Math.min(width * 9 / 16, page.Window.height * .21))
                        style: option.key
                        colors: audioPalette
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
