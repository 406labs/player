import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Window
import PlayerNative 1.0

Column {
    id: page
    readonly property bool compact: Window.height < 600
    readonly property bool crossfades: playback.audioPolicy === "always"
    signal reveal(Item section)
    EqualizerPresets { id: presets }
    spacing: compact ? 8 : 20
    SettingsText { title: true; text: qsTr("Audio") }
    DefaultPlayerCard { forAudio: true }
    SettingsCard {
        spacing: page.compact ? 8 : 12
        CompletionChoice { forAudio: true; spacing: parent.spacing }
        SettingsSlider {
            // The saved length stays, ready for when crossfade can be used again.
            enabled: page.crossfades
            label: qsTr("Crossfade"); field: "crossfade"; stepped: true
            from: 0; to: 12; unit: qsTr(" s"); zeroText: qsTr("Off")
        }
        SettingsText {
            objectName: "crossfadeHint"
            secondary: true
            text: page.crossfades ? qsTr("Blends the end of each track into the start of the next.")
                : prefs.crossfade ? qsTr("Crossfade needs “Always load next”. Your %1 s setting is saved.").arg(prefs.crossfade)
                                  : qsTr("Crossfade needs “Always load next”.")
        }
    }
    SettingsCard {
        id: sound
        spacing: page.compact ? 8 : 12
        SettingsText { heading: true; text: qsTr("Sound") }
        SettingsCheck {
            objectName: "rememberVolume"
            text: qsTr("Remember volume between launches")
            checked: prefs.rememberVolume; onToggled: prefs.rememberVolume = checked
        }
        SettingsCheck {
            objectName: "evenLoudness"
            text: qsTr("Even out loudness between videos")
            checked: prefs.evenLoudness; onToggled: prefs.evenLoudness = checked
        }
        SettingsText {
            objectName: "evenLoudnessHint"
            leftPadding: 19; secondary: true
            text: qsTr("Plays each video at a similar level. Player measures videos in the background; music isn’t changed.")
        }
        Rectangle { width: parent.width; height: 1; color: ui.border }
        Item {
            // The segments move below the heading when they don't fit beside it.
            readonly property bool stacked: heading.implicitWidth + 12 + sounds.width > width
            width: parent.width; height: stacked ? heading.height + 8 + sounds.height : sounds.height
            SettingsText {
                id: heading
                width: implicitWidth
                y: parent.stacked ? 0 : (sounds.height - height) / 2
                heading: true; text: qsTr("Equalizer")
            }
            SettingsSegments {
                id: sounds
                objectName: "equalizerSounds"
                readonly property var keys: presets.choices.map(choice => choice.key)
                compact: parent.width < 480
                x: parent.stacked ? 0 : parent.width - width
                y: parent.stacked ? heading.height + 8 : 0
                label: qsTr("Equalizer")
                options: presets.choices.map(choice => choice.name)
                descriptions: presets.choices.map(choice => choice.description)
                current: keys.indexOf(prefs.equalizer)
                onFocusedIndexChanged: if (focusedIndex >= 0) Qt.callLater(() => page.reveal(hint))
                onChosen: index => {
                    // Scroll along while the bands grow, so they end up in view.
                    tuning.following = keys[index] === "custom" && !tuning.shown
                    prefs.equalizer = keys[index]
                }
            }
        }
        // No spacing here, so the card's own spacing doesn't jump when the bands appear.
        Column {
            id: details
            width: parent.width
            SettingsText {
                id: hint
                objectName: "equalizerHint"
                secondary: true
                textFormat: Text.StyledText
                text: qsTr("Videos and music. %1").arg(sounds.preview === sounds.current ? sounds.descriptions[sounds.current]
                    : qsTr("<b>%1</b> · %2").arg(sounds.options[sounds.preview]).arg(sounds.descriptions[sounds.preview]))
            }
            Item {
                id: tuning
                objectName: "equalizerTuning"
                readonly property bool shown: prefs.equalizer === "custom"
                property bool following: false
                width: parent.width
                // Hidden bands must not take Tab focus.
                visible: height > 0
                // Only showing and hiding animate. A new window size applies at once.
                property real progress: shown ? 1 : 0
                // Unrounded, so the last step of the animation always changes the height.
                height: progress * (bands.y + bands.implicitHeight)
                onShownChanged: if (!shown) following = false
                clip: true
                Behavior on progress { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
                onHeightChanged: {
                    if (!following) return
                    // Lay the page out now, so Settings scrolls to where the card ends this frame.
                    details.forceLayout()
                    sound.column.forceLayout()
                    page.forceLayout()
                    page.reveal(tuning)
                    // A Behavior's animation doesn't report when it stops, so finish here.
                    if (progress === 1) following = false
                }
                Column {
                    id: bands
                    y: page.compact ? 8 : 12
                    width: parent.width; spacing: page.compact ? 8 : 12
                    opacity: tuning.shown ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                    EqualizerBands {
                        width: parent.width
                        compact: page.compact
                        levels: prefs.customBands
                        onMoved: (band, gain) => prefs.setCustomBand(band, gain)
                    }
                    SettingsButton {
                        objectName: "resetEqualizer"
                        text: qsTr("Reset bands")
                        onClicked: prefs.resetCustomBands()
                    }
                }
            }
        }
    }
    SettingsCard {
        spacing: page.compact ? 8 : 12
        SettingsText { heading: true; text: qsTr("Audio track choices") }
        TrackChoice { id: remembered; forAudio: true; spacing: parent.spacing }
    }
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
    RestoreDefaults {
        objectName: "restoreAudio"
        text: qsTr("Restore audio defaults")
        note: qsTr("Resets every option on this tab and clears the last choice.")
        onRestored: { prefs.restoreAudio(); remembered.refresh() }
    }
}
