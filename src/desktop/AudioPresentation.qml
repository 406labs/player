import QtQuick
import QtQuick.Window
import PlayerPrototype 1.0

Item {
    id: scene
    objectName: "audioPresentation"
    required property bool miniPlayer
    property real bottomInset: 0
    readonly property real margin: Math.max(12, Math.min(32, width * .034, height * .06))
    // Theme colors can make the scene light, so the details follow the theme too.
    readonly property bool themed: miniPlayer || audioPalette.active === "theme"
    readonly property color backdrop: themed ? ui.background : "#040912"
    readonly property color ink: themed ? ui.ink : "white"
    readonly property string stateLabel: playback.paused ? qsTr("Paused") : qsTr("Playing")
    Accessible.role: miniPlayer ? Accessible.Grouping : Accessible.StaticText
    Accessible.name: [playback.audioTitle, playback.audioArtist, stateLabel].filter(Boolean).join(", ")

    Rectangle {
        anchors.fill: parent
        visible: scene.miniPlayer
        color: ui.background
        border.color: ui.border
        WindowGrip { anchors.fill: parent }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width; height: 3; color: ui.border
            Rectangle {
                height: parent.height; color: ui.accent
                width: playback.duration > 0 ? parent.width * Math.min(1, playback.position / playback.duration) : 0
            }
        }
    }
    AudioVisualizer {
        objectName: "audioVisualizer"
        visible: !scene.miniPlayer
        // Keep the animated texture bounded on Retina and in fullscreen.
        transformOrigin: Item.TopLeft
        scale: Math.max(1, parent.width * Screen.devicePixelRatio / 1440, parent.height * Screen.devicePixelRatio / 900)
        width: parent.width / scale; height: parent.height / scale
        player: playback
        style: prefs.audioView
        colors: audioPalette
        intensity: prefs.audioIntensity
        title: playback.audioTitle
        running: visible && playback.loaded && !playback.paused &&
                 (headless || (scene.Window.window && scene.Window.window.visible &&
                               scene.Window.window.visibility !== Window.Minimized))
    }
    Rectangle {
        visible: !scene.miniPlayer
        anchors.bottom: parent.bottom
        width: parent.width
        height: Math.min(parent.height, details.height * 2 + scene.bottomInset + 2 * scene.margin)
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.alpha(scene.backdrop, 0) }
            GradientStop { position: 1; color: Qt.alpha(scene.backdrop, .93) }
        }
    }
    Item {
        id: details
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom
                  margins: scene.margin; bottomMargin: scene.margin + scene.bottomInset }
        height: scene.miniPlayer ? scene.height - 2 * scene.margin
                                 : Math.max(32, Math.min(64, scene.width * .075, scene.height * .17))
        Item {
            id: artwork
            height: parent.height; width: height
            visible: scene.miniPlayer || scene.height > 145
            Rectangle {
                objectName: "audioRecord"
                anchors.fill: parent
                visible: !cover.visible
                radius: width / 2
                color: "#111419"
                border.color: "#5f646c"
                Repeater {
                    model: 3
                    Rectangle {
                        required property int index
                        anchors.centerIn: parent
                        width: parent.width * (.85 - .15 * index); height: width
                        color: "transparent"; border.color: "#343940"; radius: width / 2
                    }
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: parent.width * .4; height: width; radius: width / 2
                    color: ui.accent
                    Rectangle { anchors.centerIn: parent; width: 4; height: 4; radius: 2; color: ui.accentInk }
                }
            }
            Image {
                id: cover
                objectName: "audioCover"
                anchors.fill: parent
                source: playback.audioCover
                visible: cover.status === Image.Ready && cover.sourceSize.width > 1
                fillMode: Image.PreserveAspectFit
                asynchronous: true; cache: false
            }
        }
        Column {
            id: metadata
            x: artwork.visible ? artwork.width + 12 : 0
            width: Math.max(0, parent.width - x - (scene.miniPlayer ? mini.restoreWidth : playbackState.width) - 12)
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: scene.miniPlayer ? -(mini.transportHeight + 8) / 2 : 0
            spacing: 3
            Text {
                objectName: "audioTitle"
                width: parent.width; color: scene.ink; elide: Text.ElideRight
                text: playback.audioTitle; textFormat: Text.PlainText
                font.pixelSize: Math.max(15, Math.min(24, scene.width * .03)); font.weight: Font.DemiBold
            }
            Text {
                objectName: "audioArtist"
                width: parent.width; color: Qt.alpha(scene.ink, .77); elide: Text.ElideRight
                visible: text.length > 0 && artwork.visible
                text: playback.audioArtist; textFormat: Text.PlainText
                font.pixelSize: Math.max(12, Math.min(16, scene.width * .02))
            }
        }
        Row {
            id: playbackState
            visible: !scene.miniPlayer
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 4
            Glyph {
                width: 14; height: 14; anchors.verticalCenter: parent.verticalCenter
                symbol: playback.paused ? "pause" : "play"; ink: scene.ink
            }
            Text { objectName: "audioState"; text: scene.stateLabel; color: scene.ink; font.pixelSize: 12 }
        }
        MiniPlayerControls {
            id: mini
            anchors { fill: parent; leftMargin: metadata.x }
            visible: scene.miniPlayer
        }
    }
}
