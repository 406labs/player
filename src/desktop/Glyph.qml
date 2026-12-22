import QtQuick

Item {
    id: glyph
    required property string symbol
    property color ink: "#d6e5e8"
    Canvas {
        id: art
        anchors.centerIn: parent
        width: 48; height: 48
        scale: Math.min(glyph.width, glyph.height) / 48
        smooth: true
        Connections {
            target: glyph
            function onSymbolChanged() { art.requestPaint() }
            function onInkChanged() { art.requestPaint() }
        }
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.scale(width / 24, height / 24)
            c.strokeStyle = glyph.ink; c.fillStyle = glyph.ink
            c.lineWidth = 1.65; c.lineCap = "round"; c.lineJoin = "round"
            function line(points, fill) {
                c.beginPath(); c.moveTo(points[0], points[1])
                for (let i = 2; i < points.length; i += 2) c.lineTo(points[i], points[i+1])
                if (fill) { c.closePath(); c.fill() } else c.stroke()
            }
            switch (glyph.symbol) {
            case "keyboard":
                c.roundedRect(1,6,22,12,2,2); c.stroke()
                for (let y of [8,11]) for (let i=0; i<6; ++i) c.fillRect(4+i*3,y,1.4,1.4)
                c.fillRect(7,14,10,1.5); break
            case "close": line([5,5,19,19]); line([5,19,19,5]); break
            case "sleep":
                // A crescent moon: a disc with an offset disc taken out of it.
                c.beginPath(); c.arc(11,13,9,0,Math.PI*2); c.fill()
                c.globalCompositeOperation = "destination-out"
                c.beginPath(); c.arc(16,8,7.5,0,Math.PI*2); c.fill()
                c.globalCompositeOperation = "source-over"; break
            case "alert":
                c.beginPath(); c.arc(12,12,9.5,0,Math.PI*2); c.stroke()
                line([12,7,12,13]); c.beginPath(); c.arc(12,16.6,1.15,0,Math.PI*2); c.fill(); break
            case "search":
                c.beginPath(); c.arc(10,10,7,0,Math.PI*2); c.stroke(); line([15,15,21,21]); break
            case "export":
                line([4,14,4,21,20,21,20,14]); line([12,15,12,3]); line([6,9,12,3,18,9]); break
            case "earlier": line([15,4,7,12,15,20]); break
            case "later": line([9,4,17,12,9,20]); break
            case "follow": line([2,11,21,3,13,22,11,13],true); break
            case "undo":
                line([9,3,3,9,9,15]); c.beginPath(); c.moveTo(3,9); c.lineTo(15,9)
                c.arc(15,14,5,-Math.PI/2,Math.PI/2); c.lineTo(10,19); c.stroke(); break
            case "target":
                c.beginPath(); c.arc(12,12,8,0,Math.PI*2); c.stroke()
                line([12,1,12,7]); line([12,17,12,23]); line([1,12,7,12]); line([17,12,23,12]); break
            case "speed":
                c.beginPath(); c.arc(12,14,9.5,Math.PI*.85,Math.PI*2.15); c.stroke()
                line([12,14,17,9]); c.beginPath(); c.arc(12,14,1.6,0,Math.PI*2); c.fill(); break
            case "markStart": case "markEnd":
                if (glyph.symbol === "markEnd") { c.translate(24,0); c.scale(-1,1) }
                line([10,4,5,4,5,20,10,20]); line([5,12,21,12]); break
            case "loop":
                line([4,14,4,10,7,7,20,7]); line([17,4,20,7,17,10])
                line([20,10,20,14,17,17,4,17]); line([7,14,4,17,7,20]); break
            case "camera":
                line([2,7,7,7,9,4,15,4,17,7,22,7,22,20,2,20,2,7])
                c.beginPath(); c.arc(12,13,4,0,Math.PI*2); c.stroke(); break
            case "scissors":
                for (const y of [6,18]) {
                    c.beginPath(); c.arc(5,y,3,0,Math.PI*2); c.stroke()
                }
                line([7,8,21,20],false); line([7,16,21,4],false); break
            case "tick": c.lineWidth = 3; line([5,12,10,18,19,5],false); break
            case "pin":
                c.beginPath(); c.arc(12,8.5,5.5,0,Math.PI*2); c.stroke(); line([12,14,12,22]); break
            case "stretch":
                line([3,4,3,20]); line([21,4,21,20]); line([7,12,17,12])
                line([10,9,7,12,10,15]); line([14,9,17,12,14,15]); break
            case "arrows": c.lineWidth = 2; line([8,9,12,5,16,9],false); line([8,15,12,19,16,15],false); break
            case "palette":
                c.beginPath(); c.arc(11,12,10,.8,6.3); c.bezierCurveTo(21,16,12,11,17.97,19.17); c.stroke()
                for (const p of [[6,11],[10,7],[16,8],[11,15]]) {
                    c.beginPath(); c.arc(p[0],p[1],1.4,0,Math.PI*2); c.stroke()
                }
                break
            case "sliders":
                for (let i=0;i<3;i++) {
                    const x = [15,7,13][i], y = 6 + i * 6
                    line([3,y,x-2,y],false); line([x+2,y,21,y],false)
                    c.beginPath(); c.arc(x,y,2,0,Math.PI*2); c.stroke()
                }
                break
            case "refresh":
                c.beginPath(); c.arc(12,12,8,-Math.PI/4,Math.PI*1.56); c.stroke()
                line([19,3,19,9,13,9]); break
            case "history":
                c.beginPath(); c.arc(12,12,9,Math.PI,Math.PI*2.82); c.stroke()
                line([1,7,3,12,8,10]); line([12,7,12,12,16,14]); break
            case "video":
                c.roundedRect(2,5,20,14,2,2); c.stroke()
                line([10,8,16,12,10,16],true); break
            case "playCircle":
                c.beginPath(); c.arc(12,12,9,0,Math.PI*2); c.stroke()
                line([10,8,16,12,10,16],true); break
            case "folder":
                line([2,19,2,5,9,5,11,7,22,7,22,19,2,19],false); line([2,10,22,10],false); break
            case "tv":
                c.strokeRect(1,4,22,14); line([7,21,17,21],false); break
            case "leaf":
                c.beginPath(); c.moveTo(21,2)
                c.bezierCurveTo(16,6,6,3,4,12)
                c.quadraticCurveTo(3,15,5,18)
                c.quadraticCurveTo(9,12,17,9)
                c.quadraticCurveTo(10,13,7,19)
                c.bezierCurveTo(16,23,23,14,21,2); c.fill()
                c.beginPath(); c.moveTo(2,22); c.quadraticCurveTo(4,17,11,13); c.stroke()
                break
            case "powerplug":
                c.lineWidth = 2.3
                line([8,2,8,8]); line([16,2,16,8]); line([4,8,20,8])
                c.beginPath(); c.moveTo(5,8); c.lineTo(5,11)
                c.bezierCurveTo(5,20,19,20,19,11); c.lineTo(19,8); c.fill()
                line([12,17,12,22]); break
            case "bookmark": line([5,2,19,2,19,22,12,17,5,22],true); break
            case "skipBack": case "skipForward":
                if (glyph.symbol === "skipBack") { c.translate(24,0); c.scale(-1,1) }
                line([1,5,12,12,1,19],true); line([12,5,23,12,12,19],true); break
            case "episodes": c.strokeRect(2,4,20,16); line([9,4,9,20],false); break
            case "previous": case "next":
                if (glyph.symbol === "next") { c.translate(24,0); c.scale(-1,1) }
                c.fillRect(4,5,3,14); line([19,5,7,12,19,19], true); break
            case "volume": case "muted":
                line([2,9,6,9,11,5,11,19,6,15,2,15],true)
                if (glyph.symbol === "muted") {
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
            case "back10": case "forward10": case "back5": case "forward5":
                c.save()
                if (glyph.symbol.startsWith("forward")) { c.translate(24,0); c.scale(-1,1) }
                c.beginPath(); c.arc(12,13,9,4.4,10); c.stroke()
                line([13,1,9,4.5,13,8], false); c.restore()
                c.lineWidth = 1.45
                if (glyph.symbol.endsWith("5")) {
                    line([14,10,10.3,10,10,13])
                    c.beginPath(); c.moveTo(10,13)
                    c.bezierCurveTo(15.6,11.4,15.5,18.8,9.8,16.2); c.stroke()
                    break
                }
                line([7.5,11.5,9.5,10.5,9.5,16.5],false)
                c.beginPath(); c.ellipse(12,10.5,4.5,6); c.stroke(); break
            case "cc":
                line([3,4,21,4,21,17,13,17,9,21,9,17,3,17,3,4],false)
                line([6,9,18,9],false); line([6,13,13,13],false); break
            case "pip": c.strokeRect(2,5,20,14); c.fillRect(11,11,9,6); break
            case "full": line([4,11,4,4,11,4],false); line([4,4,20,20],false); line([13,20,20,20,20,13],false); break
            }
        }
    }
}
