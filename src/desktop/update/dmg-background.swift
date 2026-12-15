// Render both Finder resolutions without opening a window or depending on the system appearance.
import AppKit

let width = 540, height = 240
func background(scale: Int) -> NSBitmapImageRep {
    let image = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: width * scale,
        pixelsHigh: height * scale, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true,
        isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    image.size = NSSize(width: width, height: height)
    NSGraphicsContext.saveGraphicsState()
    defer { NSGraphicsContext.restoreGraphicsState() }
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: image)!
    let context = NSGraphicsContext.current!.cgContext

    // In a tab Finder keeps the host window's size and fills the space
    // beyond the picture with white, even in dark mode.
    context.setFillColor(NSColor.white.cgColor)
    context.fill(NSRect(origin: .zero, size: image.size))

    // A quiet waveform runs through the two icons, leaving the drag direction clear.
    context.setLineCap(.round)
    context.setLineWidth(2)
    let center = CGPoint(x: width / 2, y: height - 102)
    for x in stride(from: 18, through: width - 18, by: 6) {
        let distance = abs(CGFloat(x) - center.x)
        guard distance > 48 else { continue }
        let fade = min(1, CGFloat(min(x, width - x) - 12) / 60)
        context.setStrokeColor(NSColor.black.withAlphaComponent(0.18 * fade).cgColor)
        let amplitude = 3 + 22 * pow(sin(CGFloat(x) * 0.038), 2) + 7 * sin(CGFloat(x) * 0.33)
        context.move(to: CGPoint(x: CGFloat(x), y: center.y - abs(amplitude)))
        context.addLine(to: CGPoint(x: CGFloat(x), y: center.y + abs(amplitude)))
        context.strokePath()
    }
    context.translateBy(x: center.x, y: center.y)
    context.setStrokeColor(NSColor.black.cgColor)
    context.setLineWidth(5)
    context.setLineJoin(.round)
    context.move(to: CGPoint(x: -31, y: 0))
    context.addLine(to: CGPoint(x: 31, y: 0))
    context.move(to: CGPoint(x: 14, y: 17))
    context.addLine(to: CGPoint(x: 31, y: 0))
    context.addLine(to: CGPoint(x: 14, y: -17))
    context.strokePath()
    return image
}

let file = URL(fileURLWithPath: CommandLine.arguments[1])
let size = NSSize(width: width, height: height)
if CommandLine.arguments.contains("--bookmark") {
    let bookmark = try file.bookmarkData(options: [.minimalBookmark, .withoutImplicitSecurityScope])
    FileHandle.standardOutput.write(bookmark)
} else if CommandLine.arguments.contains("--verify") {
    let bookmark = FileHandle.standardInput.readDataToEndOfFile()
    var stale = false
    let resolved: URL
    do {
        resolved = try URL(resolvingBookmarkData: bookmark, options: [.withoutUI, .withoutMounting],
                           relativeTo: nil, bookmarkDataIsStale: &stale)
    } catch {
        print("Cannot resolve \(bookmark.count)-byte Finder background bookmark for \(file.path): \(error)")
        exit(1)
    }
    guard resolved.resolvingSymlinksInPath() == file.resolvingSymlinksInPath(),
          let image = NSImage(contentsOf: resolved), image.size == size,
          [1, 2].allSatisfy({ scale in
              image.representations.contains { $0.pixelsWide == width * scale && $0.pixelsHigh == height * scale }
          }) else {
        print("Finder background must resolve to \(file.path) with 1x and 2x artwork")
        exit(1)
    }
} else {
    let artwork = NSImage(size: size)
    artwork.addRepresentation(background(scale: 1))
    artwork.addRepresentation(background(scale: 2))
    let data = artwork.tiffRepresentation(using: .lzw, factor: 0)!
    try data.write(to: file)
}
