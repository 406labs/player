import AppKit

/// Shared drawing for the bundled icon and the user's accent-colored icon.
enum AppIcon {
    static let defaultAccent = "A8D4E0"
    static func image(accent: NSColor, size: Int = 512) -> NSImage {
        let image = NSImage(size: NSSize(width: size, height: size))
        image.lockFocus()
        let transform = NSAffineTransform(); transform.scale(by: CGFloat(size) / 1024); transform.concat()
        // Leave 100 points of transparent padding on the 1024-point canvas.
        // Scale the tile and symbol together for both bundled and accent-colored icons.
        let artwork = NSAffineTransform()
        artwork.translateX(by: 512, yBy: 512)
        artwork.scale(by: 824.0 / 940.0)
        artwork.translateX(by: -512, yBy: -512)
        artwork.concat()
        let tile = NSBezierPath(roundedRect: NSRect(x: 42, y: 42, width: 940, height: 940), xRadius: 215, yRadius: 215)
        NSGradient(starting: NSColor(srgbRed: 0.15, green: 0.23, blue: 0.26, alpha: 1), ending: NSColor(srgbRed: 0.055, green: 0.09, blue: 0.105, alpha: 1))!.draw(in: tile, angle: -90)
        NSColor(calibratedWhite: 1, alpha: 0.12).setStroke(); tile.lineWidth = 3; tile.stroke()
        let play = NSBezierPath()
        play.move(to: NSPoint(x: 410, y: 300)); play.line(to: NSPoint(x: 735, y: 500))
        play.curve(to: NSPoint(x: 735, y: 530), controlPoint1: NSPoint(x: 750, y: 510), controlPoint2: NSPoint(x: 750, y: 520))
        play.line(to: NSPoint(x: 410, y: 730))
        play.curve(to: NSPoint(x: 380, y: 712), controlPoint1: NSPoint(x: 395, y: 740), controlPoint2: NSPoint(x: 380, y: 730))
        play.line(to: NSPoint(x: 380, y: 318))
        play.curve(to: NSPoint(x: 410, y: 300), controlPoint1: NSPoint(x: 380, y: 300), controlPoint2: NSPoint(x: 395, y: 290))
        play.close()
        accent.setFill(); play.fill()
        image.unlockFocus()
        return image
    }
}
