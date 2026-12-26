import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// What History shows before its first entry: a file going into a slot, among folders
// that keep their place. History loads this only while it's on screen and empty.
Flickable {
    id: empty
    objectName: "emptyHistory"
    // A file Player can open is over the window.
    required property bool dragging
    // Room for Undo at the bottom, after the last entry is removed.
    required property real reserved
    signal openRequested()
    function takeFocus() { openButton.forceActiveFocus() }

    readonly property bool narrow: width < 600
    readonly property bool compact: height < 340
    readonly property int above: compact ? 10 : narrow ? 28 : 44
    readonly property int below: compact ? 6 : narrow ? 18 : 26
    readonly property real needed: above + words.implicitHeight + below + reserved
        + (offer.visible ? offer.height + (compact ? 8 : 20) : compact ? 6 : 0)
    // The words and the offer always get their room. The picture takes what's left,
    // and the page scrolls once that would hide it.
    readonly property int lip: Math.round(Math.min(height * (compact ? .56 : .4), Math.max(compact ? 34 : 64, height - needed)))
    readonly property int side: Math.round(Math.min(208, lip * (compact ? 1.25 : 1.06)))
    contentWidth: width
    contentHeight: Math.max(height, lip + needed)
    interactive: contentHeight > height
    flickableDirection: Flickable.VerticalFlick
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    ScrollBar.vertical: ScrollBar { width: 7; policy: empty.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }

    // A red tile with a white triangle would pass for another company's logo, and an accent
    // close to the background would hide the tile. Either way, use the text color.
    readonly property bool redAccent: ui.accent.hsvSaturation > .45 && (ui.accent.hsvHue > .94 || (ui.accent.hsvHue >= 0 && ui.accent.hsvHue < .06))
    readonly property bool neutralTile: redAccent || contrast(ui.accent, ui.background) < 3
    readonly property color tileColor: neutralTile ? ui.text : ui.accent
    readonly property color tileInk: neutralTile ? ui.background : ui.accentInk
    function contrast(a, b) {
        const x = ui.luminance(a), y = ui.luminance(b)
        return (Math.max(x, y) + .05) / (Math.min(x, y) + .05)
    }

    // The system setting, which the smoke test also sets directly.
    property bool reducedMotion: Qt.styleHints.accessibility?.motionPreference === Qt.ReducedMotion
                                 && Qt.ReducedMotion !== undefined
    property real sink: dragging ? 1 : 0
    Behavior on sink {
        enabled: !empty.reducedMotion
        NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
    }

    component Action: Button {
        id: button
        property bool primary: false
        property bool plain: false
        property string glyph: ""
        property string keys: ""
        readonly property bool large: primary && !empty.compact
        readonly property color ink: primary ? ui.accentInk : plain ? ui.surface(.66) : ui.text
        implicitWidth: implicitContentWidth + 2 * horizontalPadding
        implicitHeight: large ? 40 : primary || !empty.compact ? 32 : 24
        horizontalPadding: plain ? 8 : large ? 18 : primary ? 13 : 10
        verticalPadding: 0
        opacity: enabled ? 1 : .55
        background: Rectangle {
            radius: button.large ? 10 : 8
            color: button.primary ? ui.accent : button.hovered ? ui.field : "transparent"
            border.color: button.visualFocus ? ui.ink : button.primary || button.plain ? "transparent" : ui.track
        }
        contentItem: RowLayout {
            spacing: 7
            HistoryGlyph {
                visible: !!button.glyph
                Layout.preferredWidth: 14; Layout.preferredHeight: 14
                symbol: button.glyph; ink: button.ink
            }
            Text {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: button.text; textFormat: Text.PlainText; elide: Text.ElideRight; color: button.ink
                font.pixelSize: button.large ? 14 : button.primary || !empty.compact ? 12 : 11
                font.weight: button.plain ? Font.Medium : Font.DemiBold
            }
            Text {
                visible: !!button.keys
                leftPadding: 8; text: button.keys
                color: button.ink; opacity: .65; font.pixelSize: button.large ? 13 : 12; font.weight: Font.DemiBold
            }
        }
    }

    // The picture is decoration: no pointer, focus or name of its own.
    Item {
        id: picture
        objectName: "emptyHistoryPicture"
        width: empty.width; height: empty.contentHeight
        Accessible.ignored: true
        Repeater {
            model: 4
            Item {
                id: folder
                required property int index
                readonly property int step: index < 2 ? 0 : 1
                readonly property bool after: index % 2 === 1
                readonly property real gap: empty.compact ? 8 : 20
                readonly property real tone: step ? .5 : 1
                readonly property int corner: empty.compact ? 4 : 8
                visible: !step || empty.width >= 500
                width: Math.round(empty.side * .86); height: Math.round(empty.side * (step ? .3 : .4))
                x: empty.width / 2 + (after ? 1 : -1) * (tile.width / 2 + gap + step * (width + gap)) - (after ? 0 : width)
                y: empty.lip - height
                clip: true
                Rectangle { width: parent.width * .4; height: 5 * folder.corner; radius: folder.corner; color: ui.surface(.13 * folder.tone) }
                Rectangle {
                    y: empty.compact ? 4 : 10; width: parent.width; height: parent.height + radius
                    radius: folder.corner; color: ui.surface(.13 * folder.tone)
                }
                Rectangle {
                    id: bar
                    x: Math.round(folder.width * .11); width: folder.width - 2 * x
                    y: (empty.compact ? 4 : 10) + Math.round(folder.height * .42)
                    height: empty.compact ? 2 : 4; radius: height / 2; color: ui.surface(.22 * folder.tone)
                    Rectangle {
                        width: bar.width * [.62, .3, .85, .5][folder.index]; height: bar.height; radius: bar.radius
                        color: ui.surface(.5 * folder.tone)
                    }
                }
            }
        }
        Rectangle { y: empty.lip; width: parent.width; height: parent.height - y; color: ui.surface(.05) }
        Rectangle { y: empty.lip; width: parent.width; height: 1; color: ui.surface(.16) }
        Item {
            id: tile
            objectName: "emptyHistoryTile"
            readonly property int margin: empty.compact ? 14 : 38
            readonly property real resting: empty.compact ? .66 : .74
            readonly property real shown: resting - (resting - .34) * empty.sink
            width: empty.side + 2 * margin; height: empty.side
            x: Math.round((parent.width - width) / 2); y: empty.lip - height
            Rectangle {
                objectName: "emptyHistorySlot"
                y: tile.height - height / 2; width: parent.width; height: empty.compact ? 8 : 14; radius: height / 2
                color: ui.dark ? Qt.darker(ui.background, 2) : ui.surface(.8)
                border.width: empty.dragging ? 2 : 1
                border.color: empty.dragging ? empty.tileColor : ui.surface(ui.dark ? .42 : .8)
            }
            Item {
                width: parent.width; height: parent.height; clip: true
                Rectangle {
                    x: tile.margin; y: tile.height * (1 - tile.shown)
                    width: empty.side; height: width; radius: width * .2; color: empty.tileColor
                    // The triangle of Player's icon, in the coordinates of AppIcon.cpp.
                    Canvas {
                        id: mark
                        property color ink: empty.tileInk
                        onInkChanged: requestPaint()
                        height: Math.round(empty.side * .44); width: Math.ceil(height * 366 / 440)
                        x: Math.round((parent.width - width) / 2 + empty.side * .035); y: Math.round(empty.side * .21)
                        onPaint: {
                            const c = getContext("2d"), s = height / 440
                            c.reset(); c.scale(s, s); c.translate(-380, -293)
                            c.fillStyle = mark.ink
                            c.beginPath(); c.moveTo(410, 300); c.lineTo(735, 500)
                            c.bezierCurveTo(750, 510, 750, 520, 735, 530); c.lineTo(410, 730)
                            c.bezierCurveTo(395, 740, 380, 730, 380, 712); c.lineTo(380, 318)
                            c.bezierCurveTo(380, 300, 395, 290, 410, 300)
                            c.fill()
                        }
                    }
                }
            }
        }
    }
    GridLayout {
        id: words
        columns: empty.compact ? 2 : 1
        width: Math.min(empty.width - 24, 560); x: Math.round((empty.width - width) / 2); y: empty.lip + empty.above
        columnSpacing: 8; rowSpacing: empty.narrow ? 16 : 22
        ColumnLayout {
            Layout.fillWidth: true; Layout.minimumWidth: 0
            spacing: empty.compact ? 2 : empty.narrow ? 6 : 10
            Text {
                objectName: "emptyHistoryTitle"
                Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap
                horizontalAlignment: empty.compact ? Text.AlignLeft : Text.AlignHCenter
                text: empty.dragging ? qsTr("Let go to play it") : empty.compact ? qsTr("Drop in a file") : qsTr("Drop in a video or audio file")
                color: ui.text; font.pixelSize: empty.compact ? 16 : empty.narrow ? 22 : 28; font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading; Accessible.name: text
            }
            Text {
                objectName: "emptyHistoryDetail"
                Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: empty.compact ? Infinity : 370
                Layout.alignment: Qt.AlignHCenter; wrapMode: Text.Wrap
                horizontalAlignment: empty.compact ? Text.AlignLeft : Text.AlignHCenter
                readonly property string full: qsTr("Player keeps your recent files here, grouped by folder, and remembers where you stopped in each one.")
                text: empty.compact ? qsTr("Files stay here by folder.") : full
                color: ui.surface(.66); font.pixelSize: empty.compact ? 12 : 14; lineHeight: empty.compact ? 1 : 1.2
                Accessible.role: Accessible.StaticText; Accessible.name: full
            }
        }
        Action {
            id: openButton
            objectName: "emptyHistoryOpen"
            Layout.alignment: empty.compact ? Qt.AlignVCenter : Qt.AlignHCenter
            Layout.maximumWidth: words.width * (empty.compact ? .5 : 1)
            primary: true; glyph: "plus"; text: qsTr("Open file")
            keys: empty.compact ? "" : Qt.platform.os === "osx" ? "⌘O" : "Ctrl+O"
            onClicked: empty.openRequested()
            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()
        }
    }
    // One question at a time, and none over Undo.
    GridLayout {
        id: offer
        objectName: "emptyHistoryOffer"
        readonly property bool menu: appMenu.offered
        visible: (menu || defaultOffer.offered) && !empty.reserved
        onVisibleChanged: if (!visible) defaultOffer.hidden()
        Component.onDestruction: defaultOffer.hidden()
        // A launch into a file can pass through History before playback starts.
        Timer { interval: 500; running: offer.visible && !offer.menu; onTriggered: defaultOffer.shown() }
        readonly property bool stacked: question.implicitWidth + answers.fullWidth + columnSpacing > empty.width - 24
        columns: stacked ? 1 : 2
        columnSpacing: 16; rowSpacing: empty.compact ? 3 : 8
        width: stacked ? empty.width - 24 : implicitWidth
        x: Math.round((empty.width - width) / 2); y: empty.contentHeight - height - empty.below
        Text {
            id: question
            objectName: "emptyHistoryQuestion"
            Layout.fillWidth: offer.stacked; Layout.minimumWidth: 0; wrapMode: Text.Wrap
            horizontalAlignment: offer.stacked && !empty.compact ? Text.AlignHCenter : Text.AlignLeft
            text: offer.menu ? qsTr("Add Player to your app menu?")
                : !defaultOffer.audio ? qsTr("Make Player your default for video?")
                : !defaultOffer.video ? qsTr("Make Player your default for audio?")
                : qsTr("Make Player your default for video and audio?")
            color: ui.surface(.66); font.pixelSize: empty.compact ? 12 : 13
            Accessible.role: Accessible.StaticText; Accessible.name: text
        }
        Flow {
            id: answers
            readonly property real fullWidth: accept.implicitWidth + later.implicitWidth + never.implicitWidth + 2 * spacing
            Layout.alignment: offer.stacked && !empty.compact ? Qt.AlignHCenter : Qt.AlignLeft
            Layout.preferredWidth: Math.min(fullWidth, empty.width - 24)
            spacing: 5
            Action {
                id: accept
                objectName: "emptyHistoryAccept"
                text: offer.menu ? qsTr("Add to menu") : qsTr("Make default")
                enabled: offer.menu || defaultOffer.canChange
                Accessible.description: question.text
                onClicked: { offer.menu ? appMenu.install() : defaultOffer.makeDefault(); empty.takeFocus() }
            }
            Action {
                id: later
                objectName: "emptyHistoryLater"
                plain: true; text: qsTr("Not now")
                Accessible.description: question.text
                onClicked: { offer.menu ? appMenu.dismiss(false) : defaultOffer.dismiss(false); empty.takeFocus() }
            }
            Action {
                id: never
                objectName: "emptyHistoryNever"
                plain: true; text: qsTr("Don’t ask again")
                Accessible.description: question.text
                onClicked: { offer.menu ? appMenu.dismiss(true) : defaultOffer.dismiss(true); empty.takeFocus() }
            }
        }
    }
    Component.onCompleted: defaultOffer.prepare()
}
