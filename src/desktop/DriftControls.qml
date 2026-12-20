import QtQuick
import QtQuick.Controls.Basic

// Replaces the offset chips while visual sync fixes drift. A pinned line
// stays where it is, and a second line far from it sets the rate.
Row {
    id: drift
    required property real room
    signal reveal(real time)
    signal done()
    readonly property int line: subtitleSync.selected
    readonly property bool pinned: subtitleSync.pinned >= 0
    readonly property bool compact: room < 470
    spacing: room < 420 ? 4 : 8

    function stamp(seconds) {
        const t = Math.max(0, seconds)
        const minutes = Math.floor(t / 60)
        const rest = t - minutes * 60
        return minutes + ":" + (rest < 10 ? "0" : "") + rest.toFixed(1)
    }
    function excerpt(text, limit) {
        const flat = text.replace(/\s+/g, " ").trim()
        return flat.length > limit ? flat.slice(0, limit - 1).trim() + "…" : flat
    }
    SyncButton {
        objectName: "syncPin"
        visible: !drift.pinned
        enabled: drift.line >= 0
        symbol: "pin"; text: qsTr("Pin line")
        Accessible.name: qsTr("Pin the selected line")
        ToolTip.visible: hovered; ToolTip.delay: 400
        ToolTip.text: qsTr("Keep this line where it is while you fix the rest")
        onClicked: subtitleSync.setPin(drift.line)
    }
    SyncButton {
        objectName: "syncPinned"
        visible: drift.pinned; selected: true
        symbol: "pin"
        text: (drift.compact ? "" : "“" + drift.excerpt(subtitleSync.pinText, drift.room < 620 ? 14 : 24) + "”  ") +
              drift.stamp(subtitleSync.pinTime)
        Accessible.name: qsTr("Pinned line at %1. Show it").arg(drift.stamp(subtitleSync.pinTime))
        ToolTip.visible: hovered; ToolTip.delay: 400; ToolTip.text: qsTr("Show the pinned line")
        onClicked: drift.reveal(subtitleSync.pinTime)
    }
    SyncButton {
        objectName: "syncUnpin"
        visible: drift.pinned; symbol: "close"
        Accessible.name: qsTr("Unpin line")
        onClicked: subtitleSync.setPin(-1)
    }
    SyncButton {
        objectName: "syncMatchCursor"
        visible: drift.pinned
        enabled: drift.line >= 0 && drift.line !== subtitleSync.pinned
        symbol: "target"
        text: drift.compact ? drift.stamp(playback.position) : qsTr("Match to %1").arg(drift.stamp(playback.position))
        Accessible.name: qsTr("Start the selected line at the cursor")
        ToolTip.visible: hovered; ToolTip.delay: 400
        ToolTip.text: qsTr("Pause where the selected line is spoken, then match it")
        onClicked: subtitleSync.stretch(drift.line, playback.position)
    }
    SyncButton {
        objectName: "syncDriftDone"
        primary: true; text: qsTr("Done")
        Accessible.name: qsTr("Finish fixing drift")
        onClicked: drift.done()
    }
}
