import QtQuick
import QtQuick.Window

// What Player does at the end of a video or track.
Column {
    id: completion
    required property bool forAudio
    width: parent.width; spacing: 12
    SettingsChoice {
        objectName: completion.forAudio ? "audioCompletionChoice" : "videoCompletionChoice"
        label: completion.forAudio ? qsTr("When a track finishes") : qsTr("When a video finishes")
        readonly property var options: ["ask", "always", "history", "never"]
        model: [qsTr("Ask every time"), qsTr("Always load next"), qsTr("Return to history"), qsTr("Never load next")]
        currentIndex: Math.max(0, options.indexOf(completion.forAudio ? playback.audioPolicy : playback.videoPolicy))
        onChosen: index => {
            if (completion.forAudio) playback.audioPolicy = options[index]
            else playback.videoPolicy = options[index]
        }
    }
    SettingsText {
        visible: completion.Window.height >= 480
        secondary: true
        text: completion.forAudio ? qsTr("Only audio tracks in this folder play next.")
                                  : qsTr("Only videos in this folder play next.")
    }
}
