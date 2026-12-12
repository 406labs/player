import QtQuick
import QtQuick.Controls.Basic

Button {
    id: button
    required property string symbol
    required property string label
    property bool selected: false
    Accessible.name: label
    ToolTip.visible: hovered && label.length > 0
    ToolTip.text: label
    ToolTip.delay: 500
    implicitHeight: 32
    implicitWidth: 32
    padding: Math.round((width - (width > 32 ? 23 : 20)) / 2)
    focusPolicy: Qt.TabFocus
    background: Rectangle {
        radius: 8
        color: button.down ? "#43555d" : button.hovered ? "#34454b" : button.selected ? "#29373d" : "transparent"
        border.color: button.visualFocus ? "#a8d4e0" : "transparent"
    }
    contentItem: Canvas {
        id: glyph
        opacity: button.enabled ? 1 : 0.36
        Connections { target: button; function onSymbolChanged() { glyph.requestPaint() } }
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.scale(width / 24, height / 24)
            c.strokeStyle = "#d6e5e8"; c.fillStyle = "#d6e5e8"
            c.lineWidth = 1.65; c.lineCap = "round"; c.lineJoin = "round"
            function line(points, fill) {
                c.beginPath(); c.moveTo(points[0], points[1])
                for (let i = 2; i < points.length; i += 2) c.lineTo(points[i], points[i+1])
                if (fill) { c.closePath(); c.fill() } else c.stroke()
            }
            switch (button.symbol) {
            case "episodes": c.strokeRect(2,4,20,16); line([9,4,9,20],false); break
            case "previous": case "next":
                if (button.symbol === "next") { c.translate(24,0); c.scale(-1,1) }
                c.fillRect(4,5,3,14); line([19,5,7,12,19,19], true); break
            case "volume": case "muted":
                line([2,9,6,9,11,5,11,19,6,15,2,15],true)
                if (button.symbol === "muted") {
                    line([14,9,21,16],false); line([14,16,21,9],false)
                } else {
                    for (let r of [6,10]) { c.beginPath(); c.arc(11,12,r,-0.8,0.8); c.stroke() }
                }
                break
            case "audio":
                for (let i=0;i<5;++i) {
                    const h = [3,6,10,6,3][i]
                    line([4+i*4,12-h,4+i*4,12+h],false)
                }
                break
            case "more":
                c.beginPath(); c.arc(12,12,10,0,Math.PI*2); c.stroke()
                for (let x of [7,12,17]) { c.beginPath(); c.arc(x,12,1.3,0,Math.PI*2); c.fill() }
                break
            case "play": line([7,4,20,12,7,20], true); break
            case "pause": c.fillRect(6,5,4,14); c.fillRect(14,5,4,14); break
            case "back": case "forward":
                c.save()
                if (button.symbol === "forward") { c.translate(24,0); c.scale(-1,1) }
                c.beginPath(); c.arc(12,13,9,4.4,10); c.stroke()
                line([13,1,9,4.5,13,8], false); c.restore()
                c.font = "bold 9px sans-serif"; c.textAlign = "center"; c.fillText("10",12,16.5); break
            case "cc":
                line([3,4,21,4,21,17,13,17,9,21,9,17,3,17,3,4],false)
                line([6,9,18,9],false); line([6,13,13,13],false); break
            case "pip": c.strokeRect(2.5,4.5,19,15); c.fillRect(11,11,8,6); break
            case "full": line([4,11,4,4,11,4],false); line([4,4,20,20],false); line([13,20,20,20,20,13],false); break
            }
        }
    }
}
