import QtQuick
import QtQuick.Window
import PlayerNative 1.0
// Only the interface needs these. It loads while the window opens, and would stop at a module that isn't there yet.
import QtQml
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Player's logo in the middle of the window while Player starts, over a line that moves. Both stay until the first
// cards are ready.
Item {
    id: screen
    objectName: "startScreen"
    anchors.fill: parent
    z: 100
    // History, once the interface is complete. This is a part of it from then on, so whatever Player shows over History
    // also shows over the logo, such as a message or the menu bar.
    property Item home: null
    property bool reducedMotion: Qt.styleHints.accessibility?.motionPreference === Qt.ReducedMotion
                                 && Qt.ReducedMotion !== undefined
    // Whether Qt draws in a thread of its own.
    property bool threaded: false
    signal finished()

    // Once a card can be used, each folder that answers gives the others another moment, so cards that are almost
    // ready come along. The rest is on a slow drive. Those cards say themselves that they're loading. Time in which
    // nothing could be drawn hardly counts, because answers may be waiting then.
    readonly property int awaited: historyModel.reading
    property real quiet: 0
    onAwaitedChanged: quiet = 0
    FrameAnimation {
        running: screen.home !== null && historyModel.usable && screen.awaited > 0
        onTriggered: screen.quiet += Math.min(frameTime, 1 / 30)
    }
    // How long History stays away without a card that can be used, in milliseconds. A disk that sleeps can take half
    // of it to start.
    property int patience: 30000
    ClockTimer { interval: screen.patience; singleShot: true; onTimeout: screen.late = true; Component.onCompleted: start() }
    property bool late: false
    readonly property bool ready: home !== null && (!awaited || late || quiet > .1)
    // A video that opened meanwhile comes first.
    readonly property bool overtaken: home !== null && !home.visible
    onHomeChanged: if (home) home.arriving = true
    onOvertakenChanged: if (overtaken) end()

    function end() {
        if (home) home.arriving = false
        finished()
    }
    // The cards are made while the first picture is drawn, which can take a moment. The logo waits for that.
    FrameAnimation {
        running: screen.ready && !screen.overtaken
        onTriggered: if (currentFrame > 1) screen.end()
    }

    Rectangle { anchors.fill: parent; color: ui.background }
    // Nobody can mean something they don't see yet.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }
    // The middle of the window, also once a menu bar takes some of its height.
    readonly property real middle: Window.height / 2 - (Window.height - height)
    Rectangle {
        id: logo
        objectName: "startLogo"
        readonly property real big: Math.max(1, Math.min(4, screen.width / 100, screen.Window.height / 80))
        x: Math.round((screen.width - width * big) / 2)
        y: Math.round(screen.middle - height * big / 2)
        width: 23; height: 18; radius: 3
        transformOrigin: Item.TopLeft
        scale: big
        color: ui.accent
        // The same mark as in the header. That one is painted a few pictures late.
        Image {
            width: 11; height: 11; anchors.centerIn: parent
            source: "image://mark/" + String(ui.background).slice(1)
            mipmap: true
        }
    }
    Item {
        id: line
        objectName: "startLine"
        visible: !screen.reducedMotion
        width: 34 * logo.big; height: 4
        x: (screen.width - width) / 2
        y: Math.round(screen.middle + logo.height * logo.big / 2 + 6 * logo.big)
        // How long a round takes, and how much of it is over, in seconds.
        readonly property real round: 1.1
        property real time: 0
        Rectangle {
            id: track
            anchors.fill: parent; radius: 2; clip: true
            color: ui.track
            Rectangle {
                id: runner
                objectName: "startRunner"
                // In at the left and out at the right. The first round begins where it can be seen.
                readonly property real range: track.width + width
                width: track.width * .44; height: parent.height; radius: 2
                x: (line.time / line.round * range + width) % range - width
                color: ui.accent
            }
        }
        // Qt may draw nothing while the interface is created. The line then goes on from where it stood.
        FrameAnimation {
            running: line.visible && !screen.threaded
            onTriggered: line.time += Math.min(frameTime, 1 / 30)
        }
        // With a thread of its own, it can go on meanwhile. An animator keeps the way it starts with, so it needs the
        // window's size first.
        SequentialAnimation {
            running: line.visible && screen.threaded && track.width > 0
            XAnimator { target: runner; from: 0; to: track.width; duration: 1000 * line.round * track.width / runner.range }
            SequentialAnimation {
                loops: Animation.Infinite
                XAnimator { target: runner; from: -runner.width; to: track.width; duration: 1000 * line.round }
            }
        }
    }
}
