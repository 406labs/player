import AppKit

// A document silhouette keeps media files distinct from the application itself.
// Generate each bitmap at its exact pixel size, independently of display scale.
let destination = URL(fileURLWithPath: CommandLine.arguments[1])
try FileManager.default.createDirectory(at: destination, withIntermediateDirectories: true)
let hex = UInt32(AppIcon.defaultAccent, radix: 16)!
let accent = NSColor(srgbRed: Double((hex >> 16) & 255) / 255,
                     green: Double((hex >> 8) & 255) / 255,
                     blue: Double(hex & 255) / 255, alpha: 1)
let mark = AppIcon.image(accent: accent, size: 512)

for size in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let pixels = size * scale
        let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: pixels, pixelsHigh: pixels,
                                      bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true,
                                      isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bitmap)
        let transform = NSAffineTransform()
        transform.scale(by: CGFloat(pixels) / 1024)
        transform.concat()

        let page = NSBezierPath()
        page.move(to: NSPoint(x: 192, y: 64))
        page.line(to: NSPoint(x: 832, y: 64))
        page.curve(to: NSPoint(x: 864, y: 96), controlPoint1: NSPoint(x: 850, y: 64), controlPoint2: NSPoint(x: 864, y: 78))
        page.line(to: NSPoint(x: 864, y: 704))
        page.line(to: NSPoint(x: 608, y: 960))
        page.line(to: NSPoint(x: 192, y: 960))
        page.curve(to: NSPoint(x: 160, y: 928), controlPoint1: NSPoint(x: 174, y: 960), controlPoint2: NSPoint(x: 160, y: 946))
        page.line(to: NSPoint(x: 160, y: 96))
        page.curve(to: NSPoint(x: 192, y: 64), controlPoint1: NSPoint(x: 160, y: 78), controlPoint2: NSPoint(x: 174, y: 64))
        page.close()
        NSGradient(starting: NSColor(calibratedWhite: 0.99, alpha: 1),
                   ending: NSColor(calibratedWhite: 0.81, alpha: 1))!.draw(in: page, angle: -90)
        NSColor(calibratedWhite: 0.3, alpha: 0.35).setStroke()
        page.lineWidth = 4
        page.stroke()

        let fold = NSBezierPath()
        fold.move(to: NSPoint(x: 608, y: 960))
        fold.line(to: NSPoint(x: 608, y: 736))
        fold.curve(to: NSPoint(x: 640, y: 704), controlPoint1: NSPoint(x: 608, y: 718), controlPoint2: NSPoint(x: 622, y: 704))
        fold.line(to: NSPoint(x: 864, y: 704))
        fold.close()
        NSColor(calibratedWhite: 0.73, alpha: 1).setFill()
        fold.fill()

        mark.draw(in: NSRect(x: 212, y: 120, width: 600, height: 600))
        NSGraphicsContext.restoreGraphicsState()
        let suffix = scale == 2 ? "@2x" : ""
        try bitmap.representation(using: .png, properties: [:])!.write(
            to: destination.appendingPathComponent("icon_\(size)x\(size)\(suffix).png"))
    }
}
