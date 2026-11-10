import AppKit
import SwiftUI

/// A more substantial timeline, retaining AppKit's tracking and accessibility.
struct PlaybackSlider: NSViewRepresentable {
    var value: Double
    var duration: Double
    var accent: Color
    var onChange: (Double) -> Void
    var onEditingChanged: (Bool) -> Void

    func makeNSView(context: Context) -> TimelineSlider {
        let slider = TimelineSlider()
        slider.cell = TimelineCell()
        slider.isContinuous = true
        slider.target = slider
        slider.action = #selector(TimelineSlider.changed)
        slider.setAccessibilityLabel("Playback position")
        return slider
    }

    func updateNSView(_ slider: TimelineSlider, context: Context) {
        slider.onChange = onChange
        slider.onEditingChanged = onEditingChanged
        slider.minValue = 0
        slider.maxValue = max(1, duration)
        // During tracking, the native thumb owns its position; queued playback
        // samples must not pull it back while the mouse is held down.
        if !slider.tracking { slider.doubleValue = min(slider.maxValue, max(0, value)) }
        (slider.cell as? TimelineCell)?.accent = NSColor(accent)
        slider.setAccessibilityValueDescription("\(clockTime(value)) of \(clockTime(duration))")
        slider.needsDisplay = true
    }
}

final class TimelineSlider: NSSlider {
    var onChange: ((Double) -> Void)?
    var onEditingChanged: ((Bool) -> Void)?
    private(set) var tracking = false

    @objc func changed() { onChange?(doubleValue) }

    override func mouseDown(with event: NSEvent) {
        guard isEnabled else { return }
        tracking = true
        onEditingChanged?(true)
        defer {
            tracking = false
            onEditingChanged?(false)
        }
        super.mouseDown(with: event)
    }
}

private final class TimelineCell: NSSliderCell {
    var accent = NSColor.controlAccentColor

    override func drawBar(inside rect: NSRect, flipped: Bool) {
        let track = NSRect(x: rect.minX, y: rect.midY - 4, width: rect.width, height: 8)
        NSColor.labelColor.withAlphaComponent(0.18).setFill()
        NSBezierPath(roundedRect: track, xRadius: 4, yRadius: 4).fill()
        let fraction = maxValue > minValue ? (doubleValue - minValue) / (maxValue - minValue) : 0
        let fill = NSRect(x: track.minX, y: track.minY, width: track.width * min(1, max(0, fraction)), height: track.height)
        accent.setFill()
        NSBezierPath(roundedRect: fill, xRadius: 4, yRadius: 4).fill()
    }
}
