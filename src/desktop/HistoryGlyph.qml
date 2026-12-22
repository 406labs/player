import QtQuick

Item {
    id: glyph
    required property string symbol
    property color ink: ui.muted
    implicitWidth: 16
    implicitHeight: 16
    onInkChanged: art.requestPaint()
    onSymbolChanged: art.requestPaint()
    Canvas {
        id: art
        anchors.centerIn: parent
        width: 48; height: 48
        scale: Math.min(glyph.width, glyph.height) / 48
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.scale(2, 2)
            c.strokeStyle = glyph.ink; c.fillStyle = glyph.ink
            c.lineCap = "round"; c.lineJoin = "round"; c.lineWidth = 1.7
            function line(points, filled = false) {
                c.beginPath()
                c.moveTo(points[0], points[1])
                for (let i = 2; i < points.length; i += 2) c.lineTo(points[i], points[i+1])
                if (filled) { c.closePath(); c.fill() } else c.stroke()
            }
            function circle(x,y,r,filled = false) {
                c.beginPath(); c.arc(x,y,r,0,2*Math.PI)
                if (filled) c.fill()
                else c.stroke()
            }
            switch (glyph.symbol) {
            case "trash":
                c.lineWidth = 1.4
                line([3,5,21,5]); line([9,5,9,2,15,2,15,5])
                line([5,5,6,21,18,21,19,5])
                for (let x of [9,12,15]) line([x,8,x,18])
                break
            case "search": circle(10,10,7); line([15,15,21,21]); break
            case "plus": line([12,4,12,20]); line([4,12,20,12]); break
            case "close": line([6,6,18,18]); line([6,18,18,6]); break
            case "info": circle(12,12,9); circle(12,8,1,true); line([10,11,12,11,12,16]); line([10,16,14,16]); break
            case "external": c.strokeRect(3,3,18,18); line([7,17,16,8]); line([10,8,16,8,16,14]); break
            case "more": for (let x of [5,12,19]) circle(x,12,1.7,true); break
            case "up": line([4,15,12,7,20,15]); break
            case "down": line([4,9,12,17,20,9]); break
            case "warning": line([12,3,22,21,2,21,12,3]); line([12,9,12,14]); circle(12,17,1,true); break
            case "play": line([5,3,21,12,5,21],true); break
            case "next": line([3,4,17,12,3,20],true); c.fillRect(17,4,4,16); break
            case "checking":
                c.lineWidth = 2.5
                c.globalAlpha = .3; circle(12,12,9)
                c.globalAlpha = 1; c.beginPath(); c.arc(12,12,9,-Math.PI/2,0); c.stroke()
                break
            case "update":
                circle(12,12,11,true)
                c.globalCompositeOperation = "destination-out"
                c.lineWidth = 2.2
                line([12,17,12,7]); line([7.5,11.5,12,7,16.5,11.5])
                break
            case "finished": circle(12,12,10,true); c.globalCompositeOperation = "destination-out"; line([7,12,11,16,17,8]); break
            case "unplayed": circle(12,12,9); break
            case "folder": line([2,19,2,5,9,5,11,7,22,7,22,19,2,19]); line([2,10,22,10]); break
            case "drive":
                c.beginPath(); c.roundedRect(2,7,20,10,2.5,2.5); c.stroke()
                circle(17.5,12,1.2,true); line([6,12,11,12])
                break
            case "film":
                c.strokeRect(2,4,20,16); line([7,4,7,20]); line([17,4,17,20])
                for (let y of [9,15]) { line([2,y,7,y]); line([17,y,22,y]) }
                break
            }
        }
    }
}
