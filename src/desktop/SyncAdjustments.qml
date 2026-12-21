import QtQuick
import QtQuick.Controls.Basic

Row {
    id: tools
    required property real room
    required property bool audio
    required property bool hasAudio
    required property real audioOffset
    required property real subtitleOffset
    signal selected(bool audio)
    signal driftRequested()
    readonly property bool available: audio ? hasAudio : subtitleSync.hasTrack
    readonly property bool compact: room < 410
    readonly property bool tiny: room < 250
    spacing: room < 420 ? 4 : 8

    function adjust(amount, following = false) {
        if (!available) return
        if (audio) playback.setDelay(true, playback.audioDelay + amount)
        else subtitleSync.shift(amount, following)
    }
    component Track: SyncButton {
        id: track
        required property bool sound
        required property real offset
        readonly property string label: sound ? qsTr("Audio") : qsTr("Subtitles")
        readonly property bool present: sound ? tools.hasAudio : subtitleSync.hasTrack
        readonly property string value: present ?
            (offset >= 0 ? "+" : "−") + Math.abs(offset).toFixed(2) : "—"
        enabled: present
        selected: tools.audio === sound
        symbol: sound ? "audio" : "cc"
        text: tools.compact ? value : label + "  " + value + (present ? " s" : "")
        // Keep the buttons stationary as offsets change sign or gain digits.
        width: tools.tiny ? (tools.room - 68) / 2 : tools.compact ? 100 : sound ? 136 : 158
        leftPadding: tools.tiny ? 2 : 6
        rightPadding: leftPadding
        contentItem: Row {
            spacing: 4
            Glyph {
                width: 14; height: 14; anchors.verticalCenter: parent.verticalCenter
                symbol: track.symbol; ink: track.ink
            }
            Text {
                width: track.availableWidth - 18; height: parent.height
                verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 12; font.weight: Font.DemiBold
                fontSizeMode: Text.HorizontalFit; minimumPixelSize: 8
                text: track.text; color: track.ink
            }
        }
        Accessible.name: label + " " + value + (present ? " s" : "")
        Accessible.checked: selected
        onClicked: tools.selected(sound)
    }
    Track { objectName: "audioSyncOffset"; sound: true; offset: tools.audioOffset }
    Track { objectName: "subtitleSyncOffset"; sound: false; offset: tools.subtitleOffset }
    SyncButton {
        objectName: "syncReset"
        enabled: tools.available && (tools.audio ? playback.audioDelay !== 0 : subtitleSync.adjusted)
        symbol: tools.compact ? "refresh" : ""
        text: symbol ? "" : qsTr("Reset")
        Accessible.name: tools.audio ? qsTr("Reset audio offset") : qsTr("Reset subtitle timing")
        onClicked: {
            if (tools.audio) playback.setDelay(true, 0)
            else subtitleSync.reset()
        }
    }
    SyncButton {
        objectName: "syncDrift"
        readonly property bool corrected: subtitleSync.rate !== 1
        // Seconds by which each minute of subtitles moves relative to the original.
        readonly property real perMinute: (subtitleSync.rate - 1) * 60
        enabled: subtitleSync.hasCues
        selected: corrected
        symbol: "stretch"
        text: tools.room < 520 ? "" : corrected ? qsTr("Drift %1×").arg(subtitleSync.rate.toFixed(3)) : qsTr("Fix drift…")
        Accessible.name: corrected ? qsTr("Adjust drift correction") : qsTr("Fix subtitle drift")
        ToolTip.visible: hovered; ToolTip.delay: 400
        ToolTip.text: !corrected ? qsTr("Subtitles getting earlier or later as you watch? Player can find the drift from the audio.") :
            (perMinute < 0 ? qsTr("Lines move %1 s earlier per minute. Click to adjust.")
                           : qsTr("Lines move %1 s later per minute. Click to adjust.")).arg(Math.abs(perMinute).toFixed(2))
        onClicked: tools.driftRequested()
    }
}
