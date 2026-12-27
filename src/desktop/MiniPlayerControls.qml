import QtQuick
import PlayerNative 1.0

Item {
    id: controls
    readonly property real restoreWidth: restore.width
    // The mini player briefly replaces the time with compact playback feedback.
    property string notice: ""
    // Not a QML Timer, which can cut a notice short after slow frames, as in FeedbackCard.
    ClockTimer {
        id: noticeShown
        singleShot: true; timerType: Qt.PreciseTimer
        interval: 1200
        onTimeout: controls.notice = ""
    }
    Connections {
        target: playback
        function onIndicatorRequested(symbol, text, progress) {
            if (symbol === "speed") controls.notice = playback.speedText
            else if (symbol === "muted") controls.notice = qsTr("Muted")
            else if (symbol === "volume") controls.notice = Math.round(progress * 100) + "%"
            // The option alone fits beside the buttons.
            else if (symbol === "sleep") controls.notice = sleepTimer.active ? sleepTimer.options[sleepTimer.choice] : text
            else if (symbol === "loop") controls.notice = abLoop.shortNotice
            else return
            noticeShown.start()
        }
    }
    readonly property real transportHeight: transport.height

    IconButton {
        id: restore
        objectName: "miniRestore"
        anchors { top: parent.top; right: parent.right }
        symbol: "full"; label: qsTr("Restore window")
        onClicked: shell.restore()
    }
    Row {
        id: transport
        anchors { left: parent.left; bottom: parent.bottom; leftMargin: -6 }
        spacing: 6
        IconButton {
            objectName: "miniPrevious"
            anchors.verticalCenter: parent.verticalCenter
            symbol: "previous"; label: qsTr("Previous file")
            enabled: playback.loaded && playback.hasPrevious
            onClicked: playback.stepEpisode(-1)
        }
        IconButton {
            id: play
            objectName: "miniPlay"
            width: 38; height: width
            symbol: playback.paused ? "play" : "pause"
            label: playback.paused ? qsTr("Play") : qsTr("Pause")
            enabled: playback.loaded
            background: Rectangle {
                radius: width / 2
                color: play.down ? ui.muted : play.hovered ? ui.text : ui.ink
                border.color: play.visualFocus ? ui.background : "transparent"
                border.width: 2
            }
            contentItem: Glyph { symbol: play.symbol; ink: ui.background }
            onClicked: playback.togglePause()
        }
        IconButton {
            objectName: "miniNext"
            anchors.verticalCenter: parent.verticalCenter
            symbol: "next"; label: qsTr("Next file")
            enabled: playback.loaded && playback.hasNext
            onClicked: playback.stepEpisode(1)
        }
    }
    // A minute before the sleep timer stops playback, its countdown takes the time's place.
    Row {
        id: sleepWarning
        objectName: "miniSleepWarning"
        anchors { right: parent.right; verticalCenter: transport.verticalCenter }
        visible: sleepTimer.warning
        spacing: 2
        Glyph {
            anchors.verticalCenter: parent.verticalCenter
            width: 14; height: 14; symbol: "sleep"; ink: ui.muted
        }
        Text {
            objectName: "miniSleepCountdown"
            anchors.verticalCenter: parent.verticalCenter
            rightPadding: 2
            text: sleepTimer.countdown
            color: ui.muted; font.pixelSize: 12; font.family: time.font.family
        }
        IconButton {
            objectName: "miniSleepExtend"
            anchors.verticalCenter: parent.verticalCenter
            visible: sleepTimer.canExtend
            symbol: sleepTimer.countsFiles ? "next" : "history"; label: sleepTimer.extendText
            onClicked: sleepTimer.extend()
        }
        IconButton {
            objectName: "miniSleepCancel"
            anchors.verticalCenter: parent.verticalCenter
            symbol: "close"; label: qsTr("Cancel timer")
            onClicked: sleepTimer.cancel()
        }
    }
    Text {
        id: time
        objectName: "miniTime"
        anchors { right: parent.right; rightMargin: 5; verticalCenter: transport.verticalCenter }
        visible: !sleepWarning.visible && (controls.notice !== "" || playback.duration > 0)
        text: controls.notice !== "" ? controls.notice
            : visible ? "−" + nav.timestamp(Math.max(0, playback.duration - playback.position)) : ""
        color: ui.muted; font.pixelSize: 12
        font.family: Qt.platform.os === "windows" ? "Consolas" : Qt.platform.os === "osx" ? "Menlo" : "monospace"
    }
}
