import AppKit
import PlayerPresentation

struct PictureInPicturePlacement: Codable {
    var width: CGFloat
    var horizontal: CGFloat
    var vertical: CGFloat
    var displayID: UInt32

    init(frame: NSRect, screen: NSRect, displayID: UInt32) {
        width = frame.width
        horizontal = min(1, max(0, (frame.minX - screen.minX) / max(1, screen.width - frame.width)))
        vertical = min(1, max(0, (frame.minY - screen.minY) / max(1, screen.height - frame.height)))
        self.displayID = displayID
    }

    var isValid: Bool { width.isFinite && width > 0 && horizontal.isFinite && vertical.isFinite }

    func frame(on screen: NSRect, ratio: CGFloat, minimum: CGFloat, maximum: CGFloat) -> NSRect {
        let width = min(maximum, max(minimum, self.width))
        let size = NSSize(width: width, height: width / ratio)
        return NSRect(x: screen.minX + max(0, screen.width - size.width) * min(1, max(0, horizontal)),
                      y: screen.minY + max(0, screen.height - size.height) * min(1, max(0, vertical)),
                      width: size.width, height: size.height)
    }

    static func snapped(_ frame: NSRect, to screen: NSRect) -> NSRect {
        let margin: CGFloat = 20, threshold: CGFloat = 40
        let left = screen.minX + margin, right = screen.maxX - frame.width - margin
        let bottom = screen.minY + margin, top = screen.maxY - frame.height - margin
        let x = abs(frame.minX - left) < abs(frame.minX - right) ? left : right
        let y = abs(frame.minY - bottom) < abs(frame.minY - top) ? bottom : top
        guard abs(frame.minX - x) <= threshold, abs(frame.minY - y) <= threshold else { return frame }
        return NSRect(origin: NSPoint(x: x, y: y), size: frame.size)
    }

    static func displayID(_ screen: NSScreen) -> UInt32 {
        (screen.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber)?.uint32Value ?? 0
    }
}
