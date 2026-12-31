import QtQuick

Column {
    id: page
    spacing: 16
    signal downloads()
    signal reveal(Item section)
    // The font applies when the field loses focus, so a click outside mustn't close Settings first.
    readonly property bool unsaved: fontField.text.trim() !== prefs.subtitleFont
    // Only a font that exists by that whole name, so the subtitles never ask for one that doesn't.
    function keepTyped() {
        if (unsaved && prefs.knownFont(fontField.text)) prefs.subtitleFont = fontField.text.trim()
        fontField.text = prefs.subtitleFont
    }
    function showModels() { forceLayout(); reveal(models) }
    SettingsText { title: true; text: qsTr("Subtitles") }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Language") }
        SettingsChoice {
            objectName: "languageChoice"
            label: qsTr("Preferred language")
            stacked: width < 340
            model: [qsTr("Automatic")].concat(prefs.subtitleLanguages.slice())
            currentIndex: prefs.subtitleLanguage + 1
            onChosen: index => prefs.subtitleLanguage = index - 1
        }
        SettingsText {
            objectName: "languageNote"
            secondary: true; textFormat: Text.StyledText; linkColor: ui.accent
            text: (prefs.subtitleLanguage < 0
                ? qsTr("Automatic uses your last remembered subtitle language for playback, new subtitles and %1 searches.")
                : qsTr("Used for playback, new subtitles and %1 searches. You can choose a different language each time."))
                .arg("<a href='online'>SubDL</a>")
            onLinkActivated: page.downloads()
        }
        Rectangle { width: parent.width; height: 1; color: ui.border }
        TrackChoice { id: remembered; forAudio: false }
    }
    SettingsCard {
        Item {
            width: parent.width; height: Math.max(appearance.height, reset.height)
            SettingsText {
                id: appearance
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - reset.width - 10
                heading: true; text: qsTr("Subtitle appearance")
            }
            SettingsButton {
                id: reset
                objectName: "resetSubtitleAppearance"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                height: 25; text: qsTr("Reset appearance")
                Accessible.name: qsTr("Reset subtitle appearance")
                onClicked: prefs.resetSubtitleAppearance()
            }
        }
        Item {
            width: parent.width; height: 20
            SettingsText { text: qsTr("Font"); width: 148; anchors.verticalCenter: parent.verticalCenter }
            SettingsField {
                id: fontField
                objectName: "subtitleFont"
                x: 154; width: parent.width - x
                Accessible.name: qsTr("Font family")
                text: prefs.subtitleFont; placeholderText: "sans-serif"
                onEditingFinished: prefs.subtitleFont = text.trim()
            }
        }
        SettingsSlider { label: qsTr("Font size"); field: "subtitleSize"; from: 16; to: 80 }
        SettingsSlider { label: qsTr("Outline"); field: "subtitleOutline"; to: 6; step: .5 }
        SettingsSlider {
            enabled: prefs.supportsBackground
            label: qsTr("Background opacity"); field: "subtitleBackground"
            to: 1; step: .05; unit: " %"; factor: 100
        }
        SettingsSlider { label: qsTr("Vertical position"); field: "subtitlePosition"; to: 100; unit: " %" }
        SettingsText { secondary: true; text: qsTr("0% is the top and 100% is the bottom.") }
        SettingsCheck {
            text: qsTr("Override ASS/SSA file styling")
            checked: prefs.overrideASS; onToggled: prefs.overrideASS = checked
        }
        SettingsText {
            secondary: true
            text: qsTr("Styled subtitles keep their original appearance unless overridden. Image subtitles cannot be restyled.")
        }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Subtitle timing") }
        SettingsCheck {
            objectName: "suggestSubtitleFixes"
            text: qsTr("Suggest timing fixes")
            checked: subtitleSync.suggestFixes; onToggled: subtitleSync.suggestFixes = checked
        }
        SettingsCheck {
            objectName: "autoSubtitleFixes"
            enabled: subtitleSync.suggestFixes
            text: qsTr("Apply them automatically")
            checked: subtitleSync.autoFix; onToggled: subtitleSync.autoFix = checked
        }
        SettingsText {
            secondary: true
            text: qsTr("When a video opens with subtitles you haven't adjusted, Player listens to its audio. If the subtitles drift or are out of sync, it offers Fix Subtitles. Undo or dismiss it, and Player won't offer it again for that video.")
        }
    }
    OfflineModels {
        id: models
        objectName: "offlineModels"
        onReveal: section => page.reveal(section)
    }
    RestoreDefaults {
        objectName: "restoreSubtitles"
        text: qsTr("Restore subtitle defaults")
        note: qsTr("Resets every option on this tab and clears the last choice. Offline models are kept.")
        onRestored: {
            prefs.restoreSubtitles()
            subtitleSync.suggestFixes = true
            subtitleSync.autoFix = false
            remembered.refresh()
        }
    }
}
