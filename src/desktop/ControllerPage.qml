import QtQuick
import QtQuick.Controls.Basic

Column {
    id: page
    spacing: 14
    Item {
        width: parent.width; height: 21
        SettingsText { title: true; text: qsTr("Controller layout") }
        SettingsButton {
            objectName: "resetLayout"; anchors.right: parent.right; text: qsTr("Reset layout")
            onClicked: prefs.controller = ({})
        }
    }
    Rectangle {
        width: parent.width; height: 164; radius: 8; color: ui.field
        Item {
            height: parent.height - sample.height; width: parent.width
            SettingsText {
                x: 12; width: 130; font.pixelSize: 12
                anchors.verticalCenter: parent.verticalCenter; secondary: true; text: qsTr("Live preview")
            }
            SettingsText {
                width: parent.width - 12; font.pixelSize: 12; horizontalAlignment: Text.AlignRight
                anchors.verticalCenter: parent.verticalCenter; secondary: true; text: qsTr("Controls shown at actual size")
            }
        }
        ControllerRail {
            id: sample
            objectName: "previewRail"
            preview: true; enabled: false
            anchors.bottom: parent.bottom; width: parent.width
        }
        Rectangle { anchors.fill: parent; radius: 8; border.color: ui.track; color: "transparent" }
    }
    ScrollView {
        width: parent.width; height: Math.max(100, page.height - 213)
        clip: true; contentWidth: width; contentHeight: form.implicitHeight + 8
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        Column {
            id: form
            width: page.width; spacing: 16
            SettingsCard {
                SettingsText { heading: true; text: qsTr("Layout and sizing") }
                component Mode: Item {
                    required property string label
                    required property string field
                    required property var choices
                    height: 28; width: parent.width
                    SettingsText { width: 130; anchors.verticalCenter: parent.verticalCenter; text: parent.label }
                    SettingsSegments {
                        x: 138; options: parent.choices
                        label: parent.label; current: ui.layout[parent.field]
                        onChosen: index => ui.change(parent.field, index)
                    }
                }
                Mode { label: qsTr("Layout"); field: "arrangement"; choices: [qsTr("Inline"), qsTr("Timeline above")] }
                Mode { label: qsTr("Control size"); field: "size"; choices: [qsTr("Small"), qsTr("Regular"), qsTr("Large")] }
                SettingsSlider { controller: true; label: qsTr("Controller height"); field: "height"; from: ui.minHeight; to: 140; step: 4 }
                SettingsSlider { controller: true; label: qsTr("Button spacing"); field: "gap"; to: 8 }
                SettingsSlider { controller: true; label: qsTr("Progress height"); field: "thickness"; from: 2; to: 16 }
                SettingsText {
                    secondary: true
                    text: qsTr("Progress height changes the thickness of the timeline. Narrow windows move the timeline above the buttons and group extra controls under More.")
                }
                SettingsChoice {
                    label: qsTr("Time display")
                    model: [qsTr("Elapsed + duration"), qsTr("Elapsed + remaining"), qsTr("Elapsed only"), qsTr("Hidden")]
                    currentIndex: ui.layout.time
                    onChosen: index => ui.change("time", index)
                }
            }
            SettingsCard {
                SettingsText { heading: true; text: qsTr("Visible buttons") }
                Grid {
                    width: parent.width; columns: 2; rowSpacing: 12; columnSpacing: 8
                    component Option: SettingsCheck {
                        required property string key
                        objectName: "show_" + key
                        width: (parent.width - 8) / 2
                        checked: ui.layout[key]
                        onToggled: ui.change(key, checked)
                    }
                    Option { key: "episodes"; text: qsTr("Episodes pane") }
                    Option { key: "previous"; text: qsTr("Previous / next file") }
                    Option { key: "skip"; text: qsTr("Skip backward / forward") }
                    Option { key: "volume"; text: qsTr("Volume") }
                    Option { key: "audio"; text: qsTr("Audio tracks") }
                    Option { key: "cc"; text: qsTr("Subtitles") }
                    Option { key: "pip"; text: qsTr("Picture in Picture / Mini player") }
                    Option { key: "full"; text: qsTr("Full screen") }
                }
                SettingsText { secondary: true; text: qsTr("Play/pause and the progress bar stay visible.") }
            }
            SettingsText { secondary: true; text: qsTr("Changes apply immediately, including in full screen.") }
        }
    }
}
