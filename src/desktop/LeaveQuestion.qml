import QtQuick
import QtQuick.Controls.Basic

// Someone is leaving a video whose subtitles are being created, which goes on meanwhile.
// Escape, the X or a click beside it stays in the video.
PanelPopup {
    id: panel
    objectName: "leaveQuestion"
    // In picture in picture and other small windows.
    property bool tight: false
    readonly property alias answers: answers
    readonly property alias closer: closer
    // Leaving replaces the job while the question fades out, so it keeps what it said last.
    // Nothing is done yet while the job waits for its turn or downloads a model, which is negative here.
    property real done: -1
    property string note
    property string fetched
    // A small window can cut its end off, so the percentage of a download comes first there.
    readonly property string line: known || !fetched ? note : tight ? fetched + " · " + note : note + " " + fetched
    // What a screen reader says first. It doesn't read every change that follows.
    property string summary
    readonly property bool known: done >= 0
    readonly property string percent: known ? Math.floor(done * 100) + "%" : ""
    // The part of the caption that is written. It glides to where the job is.
    property real shown: 0
    property bool settled: false
    readonly property bool reducedMotion: Qt.styleHints.accessibility?.motionPreference === Qt.ReducedMotion
    function look() {
        if (!openSubtitles.asking || !creation.busy) return
        done = creation.overall
        note = known && creation.timeLeft || creation.activity
        fetched = known || creation.progress < 0 ? "" : Math.floor(creation.progress * 100) + "%"
        if (settled) shown = Math.max(0, done)
    }
    Behavior on shown {
        enabled: panel.settled && !panel.reducedMotion
        NumberAnimation { duration: 700; easing.type: Easing.OutCubic }
    }
    x: Math.round((parent.width - width) / 2)
    y: Math.round((parent.height - height) / 2)
    width: Math.min(parent.width - 16, tight ? 340 : 420)
    padding: tight ? 12 : 20
    modal: true; focus: true
    background: Rectangle { radius: 15; color: ui.surface(.055); border.color: ui.border }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 180; easing.type: Easing.OutCubic }
        NumberAnimation { property: "scale"; from: panel.reducedMotion ? 1 : .96; to: 1; duration: 260; easing.type: Easing.OutCubic }
    }
    onAboutToShow: {
        settled = false
        shown = 0
        settled = true
        look()
        summary = [percent, line].filter(Boolean).join(", ")
    }
    onOpened: keep.forceActiveFocus(Qt.PopupFocusReason)
    onAboutToHide: openSubtitles.stay()
    Connections {
        target: openSubtitles
        function onAskingChanged() { openSubtitles.asking ? panel.open() : panel.close() }
    }
    Connections {
        target: creation
        function onChanged() { panel.look() }
    }
    contentItem: Item {
        implicitHeight: answers.y + answers.height
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        Accessible.description: panel.summary
        // A modal popup takes the keys before the window's shortcuts.
        Keys.onPressed: event => {
            const quit = event.key === Qt.Key_Q && event.modifiers === Qt.ControlModifier
            if (!quit && event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter) return
            event.accepted = true
            if (event.isAutoRepeat) return
            if (quit) Qt.quit()
            else if (stop.activeFocus) openSubtitles.stop()
            else if (closer.activeFocus) openSubtitles.stay()
            else openSubtitles.keep()
        }
        Text {
            id: title
            objectName: "leaveTitle"
            width: closer.x - 8
            text: qsTr("Keep creating subtitles?")
            font.pixelSize: panel.tight ? 13 : 14; font.weight: Font.DemiBold; color: ui.text; wrapMode: Text.Wrap
        }
        CloseButton {
            id: closer
            objectName: "leaveStay"
            anchors { right: parent.right; rightMargin: panel.tight ? -4 : -6; verticalCenter: title.verticalCenter }
            implicitWidth: 24; implicitHeight: 24
            label: qsTr("Stay in this video")
            onClicked: openSubtitles.stay()
        }
        // The progress as a caption that is being written: its words fill in the order you read them.
        Column {
            id: caption
            objectName: "leaveCaption"
            readonly property var lines: panel.tight ? [[26, 40, 18, 34, 48]] : [[34, 62, 22, 48, 30, 70], [54, 26, 78, 40]]
            function length(words) { return words.reduce((sum, word) => sum + word, 0) }
            readonly property real total: lines.reduce((sum, line) => sum + length(line), 0)
            // Before there's anything to show, a light goes over the words again and again.
            readonly property bool waiting: panel.visible && panel.done <= 0
            property real light: 0
            NumberAnimation on light {
                running: caption.waiting && !panel.reducedMotion
                from: -.25; to: 1.25; duration: 2200; loops: Animation.Infinite
            }
            y: title.height + (panel.tight ? 8 : 24)
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 9
            Repeater {
                model: caption.lines.length
                Row {
                    id: line
                    required property int index
                    readonly property var words: caption.lines[index] ?? []
                    readonly property real before: caption.lines.slice(0, index).reduce((sum, line) => sum + caption.length(line), 0)
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 7
                    Repeater {
                        model: line.words.length
                        Rectangle {
                            id: word
                            required property int index
                            readonly property real start: line.before + caption.length(line.words.slice(0, index))
                            width: line.words[index] ?? 0; height: panel.tight ? 8 : 11; radius: panel.tight ? 3 : 4; color: ui.track
                            Rectangle {
                                anchors.fill: parent; radius: parent.radius; color: ui.muted
                                visible: caption.waiting && !panel.reducedMotion
                                opacity: .8 * Math.max(0, 1 - Math.abs((word.start + word.width / 2) / caption.total - caption.light) / .3)
                            }
                            Item {
                                objectName: "leaveWritten"
                                width: Math.max(0, Math.min(word.width, panel.shown * caption.total - word.start)); height: parent.height
                                clip: true
                                Rectangle { width: word.width; height: parent.height; radius: word.radius; color: ui.accent }
                            }
                        }
                    }
                }
            }
        }
        Item {
            id: status
            objectName: "leaveStatus"
            y: caption.y + caption.height + (panel.tight ? 6 : 26)
            width: panel.tight ? parent.width : answers.x - 12
            height: panel.tight ? 19 : 48
            Accessible.role: Accessible.StaticText
            Accessible.name: [panel.percent, panel.line].filter(Boolean).join(", ")
            // Every digit takes the same room, so nothing moves while it counts.
            Row {
                id: number
                visible: panel.known
                TextMetrics { id: digit; font.pixelSize: panel.tight ? 15 : 26; font.weight: Font.DemiBold; text: "0" }
                Repeater {
                    model: panel.percent.split("")
                    Text {
                        required property string modelData
                        readonly property bool counts: modelData !== "%"
                        width: counts ? Math.ceil(digit.advanceWidth) : implicitWidth; horizontalAlignment: Text.AlignHCenter
                        text: modelData; color: counts ? ui.text : ui.muted; font: digit.font
                        Accessible.ignored: true
                    }
                }
            }
            Text {
                objectName: "leaveNote"
                readonly property bool beside: panel.tight && panel.known
                anchors { left: beside ? number.right : parent.left; leftMargin: beside ? 10 : 0; right: parent.right; bottom: parent.bottom; bottomMargin: panel.tight ? 2 : 0 }
                horizontalAlignment: beside ? Text.AlignRight : Text.AlignLeft
                text: panel.line; textFormat: Text.PlainText
                color: ui.muted; font.pixelSize: panel.known || panel.tight ? 12 : 13
                wrapMode: Text.Wrap; maximumLineCount: panel.known || panel.tight ? 1 : 2; elide: Text.ElideRight
                Accessible.ignored: true
            }
        }
        Row {
            id: answers
            spacing: 8
            anchors.right: parent.right
            y: status.y + status.height + (panel.tight ? 8 : -height)
            component Answer: SettingsButton {
                height: panel.tight ? 26 : 30; horizontalPadding: panel.tight ? 8 : 13; focusPolicy: Qt.TabFocus
                implicitWidth: implicitContentWidth + 2 * horizontalPadding
                Accessible.description: title.text
            }
            Answer {
                id: stop
                objectName: "leaveStop"
                text: qsTr("Stop")
                onClicked: openSubtitles.stop()
            }
            Answer {
                id: keep
                objectName: "leaveKeep"
                primary: true
                text: qsTr("Keep creating")
                onClicked: openSubtitles.keep()
            }
        }
    }
}
