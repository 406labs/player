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
    padding: 5
    background: Rectangle {
        radius: 6
        color: button.down || button.selected ? "#354b54" : button.hovered ? "#293c44" : "transparent"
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
            case "open": line([3,18,3,6,9,6,11,8,20,8,20,10], false); line([3,18,6,11,22,11,19,18,3,18], false); break
            case "play": line([7,4,20,12,7,20], true); break
            case "pause": c.fillRect(6,5,4,14); c.fillRect(14,5,4,14); break
            case "back": case "forward":
                if (button.symbol === "forward") { c.translate(24,0); c.scale(-1,1) }
                c.beginPath(); c.arc(12,13,7.5,3.8,8.95); c.stroke()
                line([5,4,5,9,10,9], false); break
            case "cc": c.strokeRect(2.5,5,19,14); c.font = "bold 10px sans-serif"; c.fillText("CC",4.5,15.5); break
            case "pip": c.strokeRect(2.5,4.5,19,15); c.fillRect(11,11,8,6); break
            case "full": line([4,10,4,5,9,5],false); line([15,5,20,5,20,10],false); line([20,14,20,19,15,19],false); line([9,19,4,19,4,14],false); break
            }
        }
    }
}
