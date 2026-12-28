import QtQuick
import QtQuick.Controls.Basic

// How the videos in the subtitle queue are doing. Closing it doesn't stop them.
PanelPopup {
    id: panel
    anchors.centerIn: parent
    width: Math.min(470, parent.width - 20)
    height: Math.min(body.implicitHeight + padding * 2 + 38 + scroll.anchors.bottomMargin, parent.height - 20)
    padding: width < 390 ? 12 : 20
    modal: true
    focus: true
    background: Rectangle { color: ui.background; border.color: ui.track; radius: 12 }

    readonly property bool active: subtitleQueue.active
    readonly property int ready: subtitleQueue.videos.filter(video => video.state === "ready").length
    // At the end, only the ones there's something to say about.
    readonly property var rows: active ? subtitleQueue.videos : subtitleQueue.videos.filter(video => video.state !== "ready" || video.note)
    readonly property bool lacksFiles: subtitleQueue.missing.bytes > 0
    // The video whose language is being chosen.
    property string asking: ""
    onAboutToShow: scroll.contentItem.contentY = 0
    onClosed: {
        asking = ""
        // There's nothing left to come back for.
        if (!active) subtitleQueue.clear()
    }

    contentItem: Item {
        SettingsText {
            objectName: "queueTitle"
            title: true
            text: panel.active ? (subtitleQueue.paused ? qsTr("Subtitles paused") : qsTr("Creating subtitles"))
                : panel.ready ? qsTr("Subtitles ready") : qsTr("No new subtitles")
            width: parent.width - closeButton.width - 8
        }
        CloseButton {
            id: closeButton
            objectName: "closeQueue"
            anchors { right: parent.right; top: parent.top; topMargin: -2 }
            label: panel.active ? qsTr("Hide. Creating subtitles continues") : qsTr("Close")
            onClicked: panel.close()
        }
        PanelScroll {
            id: scroll
            panel: panel
            anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 38
                      bottom: parent.bottom; bottomMargin: footer.visible ? 44 : 0 }
            contentHeight: body.implicitHeight
            Column {
                id: body
                width: scroll.width - 8
                spacing: 12
                SettingsText { objectName: "queueOutcome"; visible: !panel.active; text: subtitleQueue.outcome }
                NoticeCard {
                    objectName: "queuePaused"
                    visible: !!subtitleQueue.paused
                    title: qsTr("Waiting for you")
                    text: subtitleQueue.paused + (panel.lacksFiles ? "\n" + qsTr("%1 (%2)").arg(subtitleQueue.missing.names.join(", ")).arg(subtitleQueue.missing.size) : "")
                }
                SettingsButton {
                    objectName: "queueResume"
                    visible: !!subtitleQueue.paused
                    height: 28; primary: true
                    text: panel.lacksFiles ? qsTr("Download and continue") : qsTr("Continue")
                    onClicked: subtitleQueue.resume(panel.lacksFiles ? subtitleQueue.missing.ids : [])
                }
                Column {
                    width: parent.width
                    Repeater {
                        // A count keeps the rows, and the focus, while the videos move on.
                        model: panel.rows.length
                        Column {
                            id: job
                            required property int index
                            readonly property var video: panel.rows[index] || ({})
                            readonly property bool working: video.state === "working"
                            readonly property bool failed: video.state === "failed"
                            readonly property bool asked: !!video.file && panel.asking === video.file
                            objectName: "queueVideo" + index
                            width: parent.width; spacing: 7
                            Rectangle { width: parent.width; height: 1; color: ui.border }
                            Item {
                                width: parent.width
                                height: Math.max(26, words.height)
                                Column {
                                    id: words
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - side.width - 10
                                    spacing: 2
                                    SettingsText {
                                        objectName: "queueName"
                                        text: job.video.name || ""; heading: job.working
                                        wrapMode: Text.NoWrap; elide: Text.ElideMiddle
                                    }
                                    SettingsText {
                                        objectName: "queueNote"
                                        visible: !!text; font.pixelSize: 12
                                        text: job.working && subtitleQueue.progress < 0 ? subtitleQueue.status : job.video.note || ""
                                        color: job.failed ? (ui.dark ? "#ff928b" : "#a42319") : ui.muted
                                    }
                                }
                                Row {
                                    id: side
                                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    spacing: 10
                                    Rectangle {
                                        visible: job.working && panel.width >= 390
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 80; height: 3; radius: 2; color: ui.track
                                        Rectangle { width: parent.width * Math.max(0, subtitleQueue.progress); height: 3; radius: 2; color: ui.accent }
                                    }
                                    SettingsText {
                                        objectName: "queueState"
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: !!text; width: implicitWidth
                                        secondary: !job.working
                                        text: job.working ? (subtitleQueue.progress < 0 ? "" : Math.floor(subtitleQueue.progress * 100) + "%")
                                            : ({ ready: qsTr("Ready"), waiting: qsTr("Waiting"), skipped: qsTr("Skipped"), stopped: qsTr("Stopped") })[job.video.state] || ""
                                    }
                                    SettingsButton {
                                        objectName: "queueAction"
                                        visible: job.working || job.failed || job.video.state === "stopped"
                                        height: 26
                                        text: job.working ? qsTr("Cancel") : job.video.needsLanguage ? qsTr("Choose language…") : qsTr("Try again")
                                        Accessible.name: text + " " + (job.video.name || "")
                                        onClicked: {
                                            if (job.working) subtitleQueue.cancel(job.video.file)
                                            else if (job.video.needsLanguage) panel.asking = job.asked ? "" : job.video.file
                                            else subtitleQueue.retry(job.video.file)
                                        }
                                    }
                                    IconButton {
                                        objectName: "queueDrop"
                                        visible: job.video.state === "waiting"
                                        implicitWidth: 26; implicitHeight: 26
                                        symbol: "close"; label: qsTr("Leave out %1").arg(job.video.name || "")
                                        onClicked: subtitleQueue.cancel(job.video.file)
                                    }
                                }
                            }
                            SettingsChoice {
                                objectName: "queueLanguage"
                                visible: job.asked
                                label: qsTr("Their language"); height: 28
                                model: job.asked ? subtitleQueue.languages.map(item => item.name) : []
                                currentIndex: -1
                                displayText: currentIndex < 0 ? qsTr("Choose") : ""
                                onChosen: index => {
                                    const file = job.video.file
                                    panel.asking = ""
                                    subtitleQueue.retry(file, subtitleQueue.languages[index].code)
                                }
                            }
                            Item { width: 1; height: 1 }
                        }
                    }
                }
            }
        }
        Item {
            id: footer
            visible: panel.active || panel.ready > 0
            anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
            height: 30
            SettingsText {
                objectName: "queueLeft"
                anchors { left: parent.left; right: actions.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                secondary: true
                text: panel.active ? subtitleQueue.timeLeft : subtitleQueue.unsaved ? qsTr("They’re in each video’s subtitle menu.") : qsTr("Saved beside each video.")
            }
            Row {
                id: actions
                anchors.right: parent.right
                SettingsButton {
                    objectName: "queueStop"
                    visible: panel.active; height: 30
                    text: qsTr("Stop remaining")
                    onClicked: subtitleQueue.stop()
                }
                SettingsButton {
                    objectName: "queueSave"
                    visible: !panel.active && subtitleQueue.unsaved; height: 30
                    text: qsTr("Save beside each video")
                    onClicked: subtitleQueue.saveBeside()
                }
            }
        }
    }
}
