import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: notice
    required property bool canAnnounce
    required property bool compact
    required property int barHeight
    signal review()

    readonly property bool ready: updater.phase === "ready"
    readonly property string title: ready ? qsTr("Player %1 is ready").arg(updater.available)
                                          : qsTr("Player %1 is available").arg(updater.available)
    readonly property string detail: {
        if (ready) return qsTr("Install and restart from Updates")
        const release = updater.notes[0]
        const heading = release?.version === updater.available && release.blocks.find(block => block.type === "heading")
        return heading?.plain || qsTr("See what’s new")
    }
    visible: ready || updater.phase === "available"
    implicitHeight: compact ? 53 : 80
    readonly property real marker: Math.round(width * (width < 600 ? .5 : .55))
    readonly property real cardLeft: card.x

    // A check can finish during playback, behind Settings or in the background.
    readonly property string announcement: visible && canAnnounce && !ready ? updater.available : ""
    onAnnouncementChanged: {
        intro.stop()
        if (announcement && updater.takeAnnouncement()) intro.start()
    }
    readonly property bool reducedMotion: Qt.styleHints.accessibility?.motionPreference === Qt.ReducedMotion
                                         && Qt.ReducedMotion !== undefined
    property real sweep: 0
    property real settle: 1
    readonly property bool highlighting: intro.running && settle < .5
    SequentialAnimation {
        id: intro
        PropertyAction { target: notice; property: "settle"; value: 0 }
        NumberAnimation { target: notice; property: "sweep"; from: 0; to: 1; duration: notice.reducedMotion ? 0 : 360; easing.type: Easing.InOutCubic }
        PauseAnimation { duration: 1500 }
        NumberAnimation { target: notice; property: "settle"; to: 1; duration: notice.reducedMotion ? 0 : 380; easing.type: Easing.OutCubic }
        onStopped: notice.settle = 1
    }
    Rectangle {
        anchors.bottom: parent.top
        width: parent.width * notice.sweep
        height: notice.barHeight * (1 - notice.settle)
        color: ui.accent
    }
    Rectangle {
        y: -1; height: 2; width: parent.width
        color: ui.track; opacity: notice.settle
        Rectangle {
            width: parent.width + (notice.marker - parent.width) * notice.settle
            height: parent.height; color: ui.accent
        }
        Rectangle {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: notice.marker - parent.width / 2
            width: 15; height: 15; radius: 8
            color: ui.accentInk; border.color: ui.accent; border.width: 3
        }
    }
    Button {
        id: card
        objectName: "historyUpdate"
        x: notice.marker - width / 2
        y: (notice.compact ? 12 : 16) - (1 - notice.settle) * 8
        width: Math.min(300, notice.width - 24)
        height: notice.compact ? 35 : 48
        opacity: notice.settle
        enabled: opacity > .5
        horizontalPadding: 9; verticalPadding: 0
        Accessible.name: qsTr("Review update") + ". " + notice.title
        Accessible.description: notice.detail
        onClicked: notice.review()
        background: Rectangle {
            color: ui.surface(card.down ? .18 : card.hovered ? .14 : .10)
            radius: 11; border.color: card.visualFocus ? ui.ink : ui.track
            Rectangle {
                width: 10; height: 10; rotation: 45
                x: parent.width / 2 - 5; y: -5
                color: parent.color; border.color: parent.border.color
                Rectangle { x: 1; y: 1; width: 10; height: 10; color: parent.color }
            }
        }
        contentItem: RowLayout {
            spacing: 8
            Column {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                spacing: 2
                Text {
                    width: parent.width; text: notice.title
                    textFormat: Text.PlainText; elide: Text.ElideRight
                    color: ui.text; font.pixelSize: 12; font.weight: Font.DemiBold
                }
                Text {
                    visible: !notice.compact
                    width: parent.width; text: notice.detail
                    textFormat: Text.PlainText; elide: Text.ElideRight
                    color: ui.surface(.7); font.pixelSize: 11
                }
            }
            Rectangle {
                implicitWidth: label.implicitWidth + 20
                implicitHeight: notice.compact ? 25 : 30
                color: card.down ? ui.text : ui.ink; radius: 7
                Text {
                    id: label
                    anchors.centerIn: parent
                    text: qsTr("Review") + "  →"
                    font.pixelSize: 12; font.weight: Font.DemiBold; color: ui.background
                }
            }
        }
    }
}
