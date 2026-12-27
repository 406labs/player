import QtQuick
import PlayerNative 1.0

Rectangle {
    id: card
    required property bool compact
    required property color accent
    property real leftInset: 0
    readonly property real margin: compact ? 10 : 28
    property string symbol: ""
    property string message: ""
    property string detail: ""
    // A negative value means no progress bar. Zero is a real level.
    property real progress: -1
    readonly property int inset: compact ? 10 : 20
    readonly property int verticalInset: compact ? 7 : 16
    readonly property real availableWidth: Math.max(0, parent.width - leftInset - 2 * (margin + inset))
    readonly property real chapterSpace: chapter.visible ? chapter.height + (compact ? 2 : 4) : 0
    // A level, a position or a couple of words takes a glance. Anything longer needs time to read.
    readonly property int duration: progress >= 0 || message.length < 15 ? 1500 : 3000
    property bool shown: false
    function show(icon, text, fraction, chapter = "") {
        symbol = icon
        message = text
        detail = chapter
        progress = fraction
        shown = true
        timeout.start()
    }
    function dismiss() {
        timeout.stop()
        shown = false
    }
    // A QML Timer follows the animation clock, which falls behind on slow frames and catches up
    // when the last animation ends. That took the missed time off a notice shown in between.
    ClockTimer {
        id: timeout
        singleShot: true; timerType: Qt.PreciseTimer
        interval: card.duration
        onTimeout: card.shown = false
    }
    visible: shown && (leftInset === 0 || parent.width - leftInset >= 220 + 2 * margin)
    x: leftInset + margin
    y: compact ? 48 : 28
    width: Math.max(bar.visible ? bar.width : 0, caption.width, chapter.width) + 2 * inset
    height: caption.height + 2 * verticalInset + (bar.visible ? 15 : 0) + chapterSpace
    radius: compact ? 8 : 14
    // Swift keeps playback notices white on black in every theme. Only progress uses the accent.
    color: "#bf000000"
    border.color: compact ? "transparent" : "#1fffffff"
    Accessible.role: Accessible.StaticText
    Accessible.name: message + " " + detail
    Text {
        id: chapter
        objectName: "feedbackChapter"
        visible: card.detail.length > 0
        text: card.detail; textFormat: Text.PlainText; elide: Text.ElideRight
        x: card.inset; y: caption.y + caption.height + (card.compact ? 2 : 4)
        width: Math.min(Math.ceil(chapterMetrics.advanceWidth), card.availableWidth)
        wrapMode: Text.Wrap
        maximumLineCount: 2
        font.pixelSize: card.compact ? 10 : 13; font.weight: Font.Medium; color: "#bfffffff"
    }
    TextMetrics {
        id: chapterMetrics
        font: chapter.font
        text: card.detail
    }
    // Measure the full message independently of the previous notice's elided layout.
    TextMetrics {
        id: messageMetrics
        font: messageLabel.font
        text: card.message
    }
    Row {
        id: caption
        x: card.inset; y: card.verticalInset; spacing: card.compact ? 5 : 8
        Glyph {
            id: icon
            width: card.compact ? 15 : 22; height: width
            symbol: card.symbol; ink: "#ffffff"
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            id: messageLabel
            objectName: "feedbackMessage"
            text: card.message; textFormat: Text.PlainText; color: "white"
            font.pixelSize: card.compact ? 12 : 18
            font.weight: Font.DemiBold
            width: Math.max(0, Math.min(Math.ceil(messageMetrics.advanceWidth),
                card.availableWidth - icon.width - caption.spacing))
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Rectangle {
        id: bar
        objectName: "feedbackProgress"
        visible: !card.compact && card.progress >= 0
        x: card.inset; y: caption.y + caption.height + 10 + card.chapterSpace
        width: 180; height: 5; radius: 2.5; color: "#1fffffff"
        Rectangle {
            width: parent.width * Math.max(0, Math.min(1, card.progress))
            height: parent.height; radius: 2.5; color: card.accent
        }
    }
}
