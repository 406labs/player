import QtQuick

Column {
    id: page
    spacing: 16
    signal downloads()
    signal reveal(Item section)
    // The font applies when the field loses focus, so a click outside mustn't close Settings first.
    readonly property bool unsaved: fontField.text.trim() !== prefs.subtitleFont
    SettingsText { title: true; text: qsTr("Subtitles") }
    SettingsCard {
        SettingsChoice {
            objectName: "languageChoice"
            label: qsTr("Preferred language")
            stacked: width < 340
            model: [qsTr("Automatic")].concat(prefs.subtitleLanguages.slice())
            currentIndex: prefs.subtitleLanguage + 1
            onChosen: index => prefs.subtitleLanguage = index - 1
        }
        SettingsText {
            secondary: true
            text: prefs.subtitleLanguage < 0
                ? qsTr("Automatic uses your last remembered subtitle language for playback, searches and translations.")
                : qsTr("Used for playback, OpenSubtitles searches and translations. You can choose a different language each time.")
        }
        SettingsText {
            objectName: "rememberedSubtitles"
            visible: prefs.rememberTrackChoices
            text: qsTr("Last playback choice: %1").arg(prefs.trackSummary(false) || qsTr("File default"))
        }
    }
    SettingsCard {
        SettingsText { heading: true; text: qsTr("Subtitle appearance") }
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
    LocalModels {
        objectName: "localTranscriptionSettings"
        label: qsTr("Default model")
        modelId: transcriptionModels.preferred
        onChosen: id => transcriptionModels.preferred = id
        onReveal: section => page.reveal(section)
    }
    LocalModels {
        objectName: "localTranslationSettings"
        translation: true
        label: qsTr("Model")
        modelId: translationModels.preferred
        onChosen: id => translationModels.preferred = id
        onReveal: section => page.reveal(section)
    }
    SettingsText {
        secondary: true; textFormat: Text.StyledText; linkColor: ui.accent
        text: qsTr("Set up subtitle downloads in <a href='online'>OpenSubtitles settings</a>.")
        onLinkActivated: parent.downloads()
    }
    SettingsButton {
        objectName: "resetSubtitles"; text: qsTr("Restore subtitle style and timing")
        onClicked: { prefs.resetSubtitles(); subtitleSync.resetOptions() }
    }
}
