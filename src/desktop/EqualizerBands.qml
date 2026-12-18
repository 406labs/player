import QtQuick
import QtQuick.Controls.Basic

// Five bands to drag over the curve they add up to.
Item {
    id: editor
    // Gains in dB, bass first.
    property var levels: [0, 0, 0, 0, 0]
    property bool compact: false
    // False while a preset plays, so the curve doesn't look like what the listener hears.
    property bool active: true
    signal moved(int band, int gain)
    readonly property var names: [qsTr("Bass"), qsTr("Low mids"), qsTr("Mids"), qsTr("Presence"), qsTr("Treble")]
    readonly property var keys: ["Bass", "LowMids", "Mids", "Presence", "Treble"]
    // AudioEqualizer's bands, each two octaves wide.
    readonly property var centers: [60, 250, 1000, 3500, 10000]
    readonly property int range: 12
    readonly property real knob: 16
    readonly property real gutter: 30
    readonly property real column: (width - gutter) / centers.length
    implicitHeight: plot.height + 6 + labels.height
    onLevelsChanged: curve.requestPaint()
    onActiveChanged: curve.requestPaint()

    function frequency(hz) { return hz < 1000 ? qsTr("%1 Hz").arg(hz) : qsTr("%1 kHz").arg(hz / 1000) }
    function decibels(gain) { return qsTr("%1 dB").arg((gain > 0 ? "+" : gain < 0 ? "−" : "") + Math.abs(gain)) }

    Rectangle {
        id: plot
        x: editor.gutter; width: editor.width - x; height: editor.compact ? 112 : 160
        radius: 8; color: ui.field; border.color: ui.border
        // Where a handle at this gain has its center.
        function level(gain) { return editor.knob / 2 + (editor.range - gain) / (2 * editor.range) * (height - editor.knob) }
        Repeater {
            model: [12, 6, 0, -6, -12]
            Rectangle {
                required property int modelData
                x: 1; width: plot.width - 2; height: 1
                y: Math.round(plot.level(modelData))
                color: modelData ? ui.border : ui.track
            }
        }
        Canvas {
            id: curve
            anchors.fill: parent
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            Connections {
                target: ui
                function onAccentChanged() { curve.requestPaint() }
            }
            onPaint: {
                const c = getContext("2d")
                c.reset()
                const centers = editor.centers
                // The columns are evenly spaced, so frequencies follow a log scale between their centers.
                function hz(x) {
                    const t = x / editor.column - .5
                    const i = Math.max(0, Math.min(centers.length - 2, Math.floor(t)))
                    const a = Math.log2(centers[i]), b = Math.log2(centers[i + 1])
                    return Math.pow(2, a + (t - i) * (b - a))
                }
                // FFmpeg's equalizer filter, as AudioEqualizer sets it up.
                function response(f) {
                    const rate = 48000, w = 2 * Math.PI * f / rate
                    const power = (x0, x1, x2) => {
                        const re = x0 + x1 * Math.cos(w) + x2 * Math.cos(2 * w), im = x1 * Math.sin(w) + x2 * Math.sin(2 * w)
                        return re * re + im * im
                    }
                    let total = 0
                    for (let i = 0; i < centers.length; ++i) {
                        const gain = editor.levels[i]
                        if (!gain) continue
                        const w0 = 2 * Math.PI * centers[i] / rate, s = Math.sin(w0), k = -2 * Math.cos(w0)
                        const alpha = s * Math.sinh(Math.LN2 / 2 * 2 * w0 / s), A = Math.pow(10, gain / 40)
                        total += 10 * Math.log10(power(1 + alpha * A, k, 1 - alpha * A) / power(1 + alpha / A, k, 1 - alpha / A))
                    }
                    return total
                }
                const zero = plot.level(0), points = []
                for (let x = 0; x <= width; x += 2) points.push([x, plot.level(response(hz(x)))])
                c.beginPath()
                c.rect(1, 1, width - 2, height - 2)
                c.clip()
                const accent = ui.accent
                c.beginPath()
                c.moveTo(0, zero)
                for (const p of points) c.lineTo(p[0], p[1])
                c.lineTo(width, zero)
                c.closePath()
                c.fillStyle = Qt.rgba(accent.r, accent.g, accent.b, editor.active ? .22 : .1)
                c.fill()
                c.beginPath()
                c.moveTo(points[0][0], points[0][1])
                for (const p of points) c.lineTo(p[0], p[1])
                c.lineWidth = 2; c.lineJoin = "round"
                c.strokeStyle = editor.active ? accent : ui.muted
                c.stroke()
            }
        }
        Repeater {
            model: editor.centers.length
            Slider {
                id: band
                required property int index
                objectName: "equalizer" + editor.keys[index] + "Slider"
                x: index * editor.column; width: editor.column; height: plot.height
                orientation: Qt.Vertical
                padding: 0
                from: -editor.range; to: editor.range; stepSize: 1; snapMode: Slider.SnapAlways
                value: editor.levels[index]
                Accessible.name: editor.names[index] + " " + editor.frequency(editor.centers[index])
                Accessible.description: editor.decibels(Math.round(value))
                onMoved: editor.moved(index, Math.round(value))
                // Like other sliders, Right raises and Left lowers.
                Keys.onRightPressed: { increase(); moved() }
                Keys.onLeftPressed: { decrease(); moved() }
                background: Rectangle {
                    x: Math.round((band.width - width) / 2); y: editor.knob / 2
                    width: 2; height: band.height - editor.knob; radius: 1
                    color: band.hovered || band.pressed ? ui.muted : ui.track
                }
                handle: Rectangle {
                    x: Math.round((band.width - width) / 2)
                    y: band.visualPosition * (band.height - height)
                    width: editor.knob; height: width; radius: width / 2
                    color: editor.active ? ui.accent : ui.muted
                    border.width: 2
                    border.color: band.visualFocus ? ui.ink : ui.panel
                    scale: band.pressed ? 1.15 : 1
                    Behavior on scale { NumberAnimation { duration: 90 } }
                }
            }
        }
    }
    Repeater {
        model: [12, 0, -12]
        Text {
            required property int modelData
            width: editor.gutter - 6; horizontalAlignment: Text.AlignRight
            y: plot.level(modelData) - height / 2
            text: modelData > 0 ? "+" + modelData : modelData < 0 ? "−" + -modelData : "0"
            font.pixelSize: 11; color: ui.muted
            Accessible.ignored: true
        }
    }
    Row {
        id: labels
        x: editor.gutter; y: plot.height + 6
        Repeater {
            model: editor.centers.length
            Column {
                required property int index
                width: editor.column
                Text {
                    objectName: "equalizer" + editor.keys[index] + "Value"
                    width: parent.width; horizontalAlignment: Text.AlignHCenter
                    text: editor.decibels(editor.levels[index])
                    font.pixelSize: 13; font.weight: Font.DemiBold; color: ui.text
                }
                Text {
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                    text: editor.names[index]; font.pixelSize: 12; color: ui.text
                }
                Text {
                    visible: !editor.compact
                    width: parent.width; horizontalAlignment: Text.AlignHCenter
                    text: editor.frequency(editor.centers[index]); font.pixelSize: 11; color: ui.muted
                }
            }
        }
    }
}
