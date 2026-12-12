import QtQuick
import QtQuick.Controls.Basic

Popup {
    id: dialog
    objectName: "settingsPopup"
    required property color accent
    property bool styling: false
    property string rememberedAudio: ""
    property string rememberedSubs: ""
    function refreshChoices() {
        rememberedAudio = prefs.trackSummary(true)
        rememberedSubs = prefs.trackSummary(false)
    }
    onAboutToShow: refreshChoices()
    anchors.centerIn: parent
    modal: true
    focus: true
    padding: 16
    width: Math.min(parent.width - 16, 424)
    height: Math.min(parent.height - 16, 2 * padding + header.height + form.height + footer.height + 24)
    palette.window: "#1a252b"
    palette.base: "#10191d"
    palette.button: "#304149"
    palette.buttonText: "#edf4f6"
    palette.windowText: "#edf4f6"
    palette.text: "#edf4f6"
    palette.highlight: accent
    palette.highlightedText: "#10191d"
    background: Rectangle { color: "#1a252b"; radius: 12; border.color: "#42535c" }
    onStylingChanged: scroll.contentItem.contentY = 0

    component Section: Button {
        id: section
        width: header.width / 2
        height: 34
        font.pixelSize: 13
        font.bold: highlighted
        background: Rectangle {
            radius: 7
            color: section.highlighted ? "#354b54" : section.hovered ? "#283941" : "transparent"
            border.color: section.visualFocus ? dialog.accent : "transparent"
        }
        contentItem: Text {
            text: section.text
            font: section.font
            color: section.highlighted ? dialog.accent : "#e6eef0"
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }
    component Toggle: Switch {
        width: form.width
        font.pixelSize: 13
        leftPadding: 0
    }
    component Adjustment: Column {
        id: adjustment
        required property string title
        required property string field
        property alias from: slider.from
        property alias to: slider.to
        property alias step: slider.stepSize
        property string unit: " pt"
        property real scaleValue: 1
        width: form.width
        Label { text: adjustment.title; font.pixelSize: 13 }
        Slider {
            id: slider
            objectName: adjustment.field + "Slider"
            width: parent.width; height: 28
            padding: 6
            rightPadding: 64
            Accessible.name: adjustment.title
            value: prefs[adjustment.field]
            onMoved: prefs[adjustment.field] = value
            background: Rectangle {
                x: slider.leftPadding + slider.handle.width / 2
                y: (slider.height - height) / 2
                width: slider.availableWidth - slider.handle.width
                height: 4; radius: 2; color: "#47565e"
                Rectangle {
                    width: parent.width * slider.visualPosition; height: parent.height
                    radius: 2; color: dialog.accent
                }
            }
            handle: Rectangle {
                x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
                y: (slider.height - height) / 2
                width: 12; height: 12; radius: 6
                color: slider.pressed ? "#fff" : dialog.accent
                border.color: slider.visualFocus ? "#fff" : "transparent"
            }
            Label {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                color: dialog.accent
                text: Math.round(slider.value * adjustment.scaleValue * 10) / 10 + adjustment.unit
            }
        }
    }

    contentItem: Item {
        Row {
            id: header
            width: parent.width
            Section { text: qsTr("Playback"); highlighted: !dialog.styling; onClicked: dialog.styling = false }
            Section {
                objectName: "subtitleSettings"
                text: qsTr("Subtitles"); highlighted: dialog.styling; onClicked: dialog.styling = true
            }
        }
        ScrollView {
            id: scroll
            anchors {
                left: parent.left; right: parent.right
                top: header.bottom; bottom: footer.top; topMargin: 12; bottomMargin: 12
            }
            clip: true
            contentWidth: availableWidth
            contentHeight: form.height
            Column {
                id: form
                width: scroll.availableWidth - 10
                spacing: 8
                Column {
                    visible: !dialog.styling
                    spacing: 6
                    Label { text: qsTr("When a file finishes") }
                    ComboBox {
                        id: completion
                        width: form.width
                        Accessible.name: qsTr("When a file finishes")
                        readonly property var options: ["ask", "always", "history", "never"]
                        model: [qsTr("Ask every time"), qsTr("Always load next"),
                                qsTr("Return to history"), qsTr("Never load next")]
                        currentIndex: Math.max(0, options.indexOf(playback.policy))
                        onActivated: playback.policy = options[currentIndex]
                    }
                    Toggle {
                        objectName: "rememberVolume"
                        text: qsTr("Remember volume between launches")
                        checked: prefs.rememberVolume
                        onToggled: prefs.rememberVolume = checked
                    }
                    Toggle {
                        objectName: "timelinePreviews"
                        text: qsTr("Show timeline thumbnails on hover")
                        checked: prefs.previews
                        onToggled: prefs.previews = checked
                    }
                    Rectangle { width: form.width; height: 1; color: "#42535c" }
                    Toggle {
                        objectName: "rememberTrackChoices"
                        text: qsTr("Remember choices for new files")
                        checked: prefs.rememberTrackChoices
                        onToggled: prefs.rememberTrackChoices = checked
                    }
                    Label {
                        width: form.width
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                        color: "#afc0c8"
                        text: qsTr("Match audio and subtitles by language and type. Choices saved for a specific file take priority.")
                    }
                    Label {
                        width: form.width
                        wrapMode: Text.Wrap
                        text: qsTr("Audio: %1").arg(dialog.rememberedAudio || qsTr("File default"))
                    }
                    Label {
                        width: form.width
                        wrapMode: Text.Wrap
                        text: qsTr("Subtitles: %1").arg(dialog.rememberedSubs || qsTr("File default"))
                    }
                    Button {
                        text: qsTr("Clear remembered choices")
                        enabled: dialog.rememberedAudio.length > 0 || dialog.rememberedSubs.length > 0
                        onClicked: { prefs.clearTrackChoices(); dialog.refreshChoices() }
                    }
                }
                Column {
                    visible: dialog.styling
                    spacing: 8
                    Label { text: qsTr("Font family") }
                    TextField {
                        width: form.width
                        Accessible.name: qsTr("Font family")
                        text: prefs.subtitleFont
                        placeholderText: "sans-serif"
                        onEditingFinished: prefs.subtitleFont = text.trim()
                    }
                    Adjustment { title: qsTr("Font size"); field: "subtitleSize"; from: 16; to: 80; step: 1 }
                    Adjustment { title: qsTr("Outline"); field: "subtitleOutline"; to: 6; step: 0.5 }
                    Adjustment {
                        visible: prefs.supportsBackground
                        title: qsTr("Background opacity"); field: "subtitleBackground"
                        to: 1; step: 0.05; unit: "%"; scaleValue: 100
                    }
                    Adjustment {
                        title: qsTr("Vertical position"); field: "subtitlePosition"
                        to: 100; step: 1; unit: "%"
                    }
                    Toggle {
                        text: qsTr("Override ASS/SSA file styling")
                        checked: prefs.overrideASS
                        onToggled: prefs.overrideASS = checked
                    }
                    Label {
                        width: form.width
                        wrapMode: Text.Wrap
                        color: "#afc0c8"
                        font.pixelSize: 12
                        text: qsTr("0% places subtitles at the top and 100% at the bottom. Image subtitles keep their original appearance.")
                    }
                }
            }
        }
        Item {
            id: footer
            width: parent.width; height: 34
            anchors.bottom: parent.bottom
            Button {
                objectName: "resetSettings"
                text: qsTr("Restore defaults")
                height: parent.height
                onClicked: {
                    if (dialog.styling) prefs.resetSubtitles()
                    else { prefs.resetPlayback(); dialog.refreshChoices() }
                }
            }
            Button {
                text: qsTr("Done")
                height: parent.height; width: 76
                anchors.right: parent.right
                onClicked: dialog.close()
            }
        }
    }
}
