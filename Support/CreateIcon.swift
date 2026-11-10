import AppKit

let destination = URL(fileURLWithPath: CommandLine.arguments[1])
try FileManager.default.createDirectory(at: destination, withIntermediateDirectories: true)
for size in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let pixels = size * scale
        let image = NSImage(size: NSSize(width: pixels, height: pixels))
        image.lockFocus()
        let transform = NSAffineTransform(); transform.scale(by: CGFloat(pixels) / 1024); transform.concat()
        let tile = NSBezierPath(roundedRect: NSRect(x: 42, y: 42, width: 940, height: 940), xRadius: 215, yRadius: 215)
        NSGradient(starting: NSColor(calibratedWhite: 0.19, alpha: 1), ending: NSColor(calibratedWhite: 0.065, alpha: 1))!.draw(in: tile, angle: -90)
        NSColor(calibratedWhite: 1, alpha: 0.12).setStroke(); tile.lineWidth = 3; tile.stroke()
        let play = NSBezierPath()
        play.move(to: NSPoint(x: 410, y: 300)); play.line(to: NSPoint(x: 735, y: 500))
        play.curve(to: NSPoint(x: 735, y: 530), controlPoint1: NSPoint(x: 750, y: 510), controlPoint2: NSPoint(x: 750, y: 520))
        play.line(to: NSPoint(x: 410, y: 730))
        play.curve(to: NSPoint(x: 380, y: 712), controlPoint1: NSPoint(x: 395, y: 740), controlPoint2: NSPoint(x: 380, y: 730))
        play.line(to: NSPoint(x: 380, y: 318))
        play.curve(to: NSPoint(x: 410, y: 300), controlPoint1: NSPoint(x: 380, y: 300), controlPoint2: NSPoint(x: 395, y: 290))
        play.close()
        NSGradient(starting: NSColor(calibratedRed: 1, green: 0.76, blue: 0.48, alpha: 1),
                   ending: NSColor(calibratedRed: 0.91, green: 0.43, blue: 0.26, alpha: 1))!.draw(in: play, angle: -90)
        image.unlockFocus()
        let bitmap = NSBitmapImageRep(data: image.tiffRepresentation!)!
        let suffix = scale == 2 ? "@2x" : ""
        try bitmap.representation(using: .png, properties: [:])!.write(to: destination.appendingPathComponent("icon_\(size)x\(size)\(suffix).png"))
    }
}
