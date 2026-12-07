import AppKit
import SwiftUI
import PlayerCore
import PlayerPresentation

struct PlayerSlider: NSViewRepresentable {
    @Binding var value: Double
    var range: ClosedRange<Double>
    var step: Double? = nil
    var accent: Color
    var label: String
    var onEditingChanged: (Bool) -> Void = { _ in }

    func makeNSView(context: Context) -> PlayerNativeSlider {
        let slider = PlayerNativeSlider()
        let cell = PlayerSliderCell(); cell.progressHeight = 3
        slider.cell = cell; slider.focusRingType = .none
        slider.controlSize = .mini; slider.isContinuous = true
        slider.target = slider; slider.action = #selector(PlayerNativeSlider.changed)
        return slider
    }

    func updateNSView(_ slider: PlayerNativeSlider, context: Context) {
        slider.minValue = range.lowerBound; slider.maxValue = range.upperBound
        slider.step = step
        slider.isEnabled = context.environment.isEnabled
        slider.onChange = { value = $0 }
        slider.onEditingChanged = onEditingChanged
        (slider.cell as? PlayerSliderCell)?.accent = NSColor(accent)
        if !slider.tracking { slider.doubleValue = value }
        slider.needsDisplay = true
        slider.setAccessibilityLabel(label)
    }
}

final class PlayerNativeSlider: NSSlider {
    var step: Double? {
        didSet { (cell as? PlayerSliderCell)?.tickStep = step; needsDisplay = true }
    }
    var onChange: ((Double) -> Void)?
    var onEditingChanged: ((Bool) -> Void)?
    private(set) var tracking = false
    override var mouseDownCanMoveWindow: Bool { false }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
    @objc func changed() {
        guard isEnabled else { return }
        if let step, step > 0 {
            doubleValue = min(maxValue, max(minValue, minValue + ((doubleValue - minValue) / step).rounded() * step))
        }
        onChange?(doubleValue)
    }
    private func increment(_ direction: Double) -> Bool {
        guard isEnabled, let step, step > 0 else { return false }
        doubleValue = min(maxValue, max(minValue, doubleValue + direction * step))
        changed(); return true
    }
    override func keyDown(with event: NSEvent) {
        guard isEnabled else { return }
        if [123, 125].contains(event.keyCode), increment(-1) { return }
        if [124, 126].contains(event.keyCode), increment(1) { return }
        super.keyDown(with: event)
    }
    override func accessibilityPerformIncrement() -> Bool { isEnabled && (increment(1) || super.accessibilityPerformIncrement()) }
    override func accessibilityPerformDecrement() -> Bool { isEnabled && (increment(-1) || super.accessibilityPerformDecrement()) }
    override func mouseDown(with event: NSEvent) {
        guard isEnabled else { return }
        tracking = true; onEditingChanged?(true)
        defer { tracking = false; onEditingChanged?(false) }
        super.mouseDown(with: event)
    }
}

/// One track and thumb renderer for playback, volume, and settings.
final class PlayerSliderCell: NSSliderCell {
    var accent = NSColor.controlAccentColor
    var progressHeight: CGFloat = 8
    var tickStep: Double?
    var bookmarkTimes: [Double] = []
    var introInterval: IntroInterval?
    var outroInterval: IntroInterval?
    private let bookmarkSymbol = NSImage(systemSymbolName: "bookmark.fill", accessibilityDescription: nil)

    override func drawKnob(_ knobRect: NSRect) {
        // Native mini-slider thumbs have an optical vertical offset; our circular thumb follows the track instead.
        let track = barRect(flipped: controlView?.isFlipped ?? false)
        let diameter = min(knobRect.width, max(10, progressHeight + 4))
        let thumb = NSRect(x: knobRect.midX - diameter / 2, y: track.midY - diameter / 2, width: diameter, height: diameter)
        if let view = controlView, view.window?.firstResponder === view {
            accent.withAlphaComponent(0.35).setStroke()
            let ring = NSBezierPath(ovalIn: thumb.insetBy(dx: -3, dy: -3))
            ring.lineWidth = 2; ring.stroke()
        }
        accent.withAlphaComponent(isEnabled ? 1 : 0.35).setFill()
        NSBezierPath(ovalIn: thumb).fill()
    }

    override func barRect(flipped: Bool) -> NSRect {
        let rect = super.barRect(flipped: flipped)
        return NSRect(x: rect.minX, y: rect.midY - progressHeight / 2, width: rect.width, height: progressHeight)
    }
    func paintedTrackRect(flipped: Bool) -> NSRect {
        let rect = barRect(flipped: flipped)
        // Match the native thumb's travel: its center stops half a native knob-width inside each edge.
        // Leave barRect unchanged so AppKit's dragging and hit testing keep their original geometry.
        let inset = min(rect.width / 2, knobRect(flipped: flipped).width / 2)
        return NSRect(x: rect.minX + inset, y: rect.midY - progressHeight / 2,
                      width: max(0, rect.width - 2 * inset), height: progressHeight)
    }

    override func drawBar(inside rect: NSRect, flipped: Bool) {
        let track = paintedTrackRect(flipped: flipped)
        // Cut gaps out of the track, preserving its played/unplayed colors.
        // The thumb and bookmarks are drawn after restoring the clip.
        NSGraphicsContext.saveGraphicsState()
        let clip = NSBezierPath(rect: track.insetBy(dx: -1, dy: -1)); clip.windingRule = .evenOdd
        var segments: [IntroInterval] = []
        for interval in [introInterval, outroInterval].compactMap({ $0 })
            .filter({ $0.isValid(duration: maxValue) && $0.start >= minValue && maxValue > minValue })
            .sorted(by: { $0.start < $1.start }) {
            if let last = segments.last, interval.start <= last.end {
                segments[segments.count - 1].end = max(last.end, interval.end)
            } else { segments.append(interval) }
        }
        for interval in segments {
            let start = track.minX + track.width * CGFloat((interval.start - minValue) / (maxValue - minValue))
            let end = track.minX + track.width * CGFloat((interval.end - minValue) / (maxValue - minValue))
            let dash = min(5, max(1, (end - start) / 3)), gap = min(3, dash * 0.6)
            var x = start + dash
            while x < end {
                clip.appendRect(NSRect(x: x, y: track.minY - 1, width: min(gap, end - x), height: track.height + 2))
                x += dash + gap
            }
        }
        clip.addClip()
        NSColor.labelColor.withAlphaComponent(isEnabled ? 0.18 : 0.08).setFill()
        NSBezierPath(roundedRect: track, xRadius: progressHeight / 2, yRadius: progressHeight / 2).fill()
        let fillWidth = min(track.width, max(0, knobRect(flipped: flipped).midX - track.minX))
        let fill = NSRect(x: track.minX, y: track.minY, width: fillWidth, height: track.height)
        accent.withAlphaComponent(isEnabled ? 1 : 0.35).setFill()
        NSBezierPath(roundedRect: fill, xRadius: progressHeight / 2, yRadius: progressHeight / 2).fill()
        NSGraphicsContext.restoreGraphicsState()
        if maxValue > minValue, !bookmarkTimes.isEmpty,
           let symbol = bookmarkSymbol?.withSymbolConfiguration(.init(paletteColors: [.labelColor])) {
            // Use the thumb's actual travel so markers stay aligned at both ends.
            let height = max(12, progressHeight + 6)
            let width = height * symbol.size.width / symbol.size.height
            NSGraphicsContext.saveGraphicsState()
            let shadow = NSShadow()
            shadow.shadowColor = NSColor.windowBackgroundColor
            shadow.shadowBlurRadius = 2; shadow.shadowOffset = .zero; shadow.set()
            for time in bookmarkTimes where time.isFinite && time >= minValue && time <= maxValue {
                let x = track.minX + track.width * CGFloat((time - minValue) / (maxValue - minValue))
                let marker = NSRect(x: x - width / 2, y: track.midY - height / 2, width: width, height: height)
                symbol.draw(in: marker, from: .zero, operation: .sourceOver,
                            fraction: isEnabled ? 0.95 : 0.35, respectFlipped: true, hints: nil)
            }
            NSGraphicsContext.restoreGraphicsState()
        }
        if let step = tickStep, step.isFinite, step > 0, maxValue > minValue {
            let intervals = (maxValue - minValue) / step
            guard intervals.isFinite, intervals <= 200 else { return }
            let direction: CGFloat = flipped ? 1 : -1
            NSColor.labelColor.withAlphaComponent(isEnabled ? 0.4 : 0.15).setStroke()
            let ticks = NSBezierPath(); ticks.lineWidth = 1; ticks.lineCapStyle = .round
            for index in 0...Int(intervals.rounded(.down)) {
                let x = track.minX + track.width * CGFloat(Double(index) / intervals)
                ticks.move(to: NSPoint(x: x, y: track.midY + direction * 4))
                ticks.line(to: NSPoint(x: x, y: track.midY + direction * 7))
            }
            ticks.stroke()
        }
    }
}
