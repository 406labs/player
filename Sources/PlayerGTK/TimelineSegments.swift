import CAdwaita
import CGtk4
import PlayerCore
import PlayerPresentation

/// A horizontal stretch of the timeline, in the timeline's own coordinates.
struct TimelineSpan: Equatable {
    var start: Double
    var end: Double

    func overlaps(_ other: TimelineSpan) -> Bool { start < other.end && end > other.start }
}

/// Where the dashed intro and outro marks go, with the Mac timeline's dash and gap lengths.
enum SegmentMarks {
    /// The valid segments' spans on the track, merged where they overlap. A span is at least a pixel wide.
    static func spans(_ segments: [IntroInterval?], on track: TimelineTrack) -> [TimelineSpan] {
        guard track.duration > 0, track.length > 0 else { return [] }
        var merged: [IntroInterval] = []
        for interval in segments.compactMap({ $0 }).filter({ $0.isValid(duration: track.duration) })
            .sorted(by: { $0.start < $1.start }) {
            if let last = merged.last, interval.start <= last.end {
                merged[merged.count - 1].end = max(last.end, interval.end)
            } else { merged.append(interval) }
        }
        return merged.map { interval in
            let start = track.x(at: interval.start)
            return TimelineSpan(start: start, end: max(track.x(at: interval.end), start + 1))
        }
    }

    /// The dashes along `spans`, cut away wherever the knob sits so it stays on top.
    static func dashes(along spans: [TimelineSpan], leaving knob: TimelineSpan?) -> [TimelineSpan] {
        var dashes: [TimelineSpan] = []
        for span in spans {
            let dash = min(5, max(1, (span.end - span.start) / 3)), gap = min(3, dash * 0.6)
            var x = span.start
            while x < span.end {
                let run = TimelineSpan(start: x, end: min(x + dash, span.end))
                if let knob, run.overlaps(knob) {
                    if run.start < knob.start { dashes.append(TimelineSpan(start: run.start, end: knob.start)) }
                    if knob.end < run.end { dashes.append(TimelineSpan(start: knob.end, end: run.end)) }
                } else {
                    dashes.append(run)
                }
                x += dash + gap
            }
        }
        return dashes
    }

    /// Whether the knob covers part of a mark, so moving it changes what the marks show.
    static func knob(_ knob: TimelineSpan, touches spans: [TimelineSpan]) -> Bool {
        spans.contains { $0.overlaps(knob) }
    }
}

/// Dashed marks over the timeline's trough for the detected intro and outro.
/// The scale cannot cut gaps out of its own trough, so a drawing area on top strokes them
/// in the foreground color, which reads against both the played and unplayed fill.
final class TimelineSegments {
    /// The scale with the marks laid over it; takes the scale's place in the controls.
    let widget: Widget
    private let scale: Widget
    private let area: Widget
    private let model: PlayerModel
    /// The knob span the marks were last drawn around.
    private var drawnKnob: TimelineSpan?
    /// Keeps the knob's outline clear of the dashes.
    private static let knobMargin = 1.0

    init(scale: Widget, model: PlayerModel) {
        self.scale = scale
        self.model = model
        area = gtk_drawing_area_new()
        gtk_widget_set_can_target(area, 0)
        widget = gtk_overlay_new()
        gtk_overlay_set_child(cast(widget), scale)
        gtk_overlay_add_overlay(cast(widget), area)
        gtk_widget_set_hexpand(widget, 1)
        setDrawFunc(area) { [weak self] context in self?.draw(context) }
        // Fires for playback and for dragging alike, which is when the knob moves.
        onSignal(raw(scale), "value-changed") { [weak self] in self?.knobMoved() }
        ObservationBridge(scheduler: GLibScheduler.shared).bind({ [weak model] in
            (model?.playbackIntro, model?.playbackOutro, model?.duration ?? 0)
        }) { [weak self] _ in
            guard let self else { return }
            gtk_widget_queue_draw(self.area)
        }
    }

    private var track: TimelineTrack { TimelineTrack(scale: scale, duration: model.duration) }

    private var spans: [TimelineSpan] { SegmentMarks.spans([model.playbackIntro, model.playbackOutro], on: track) }

    private var sliderRange: TimelineSpan {
        var start: Int32 = 0, end: Int32 = 0
        gtk_range_get_slider_range(cast(scale), &start, &end)
        return TimelineSpan(start: Double(start) - Self.knobMargin, end: Double(end) + Self.knobMargin)
    }

    /// Redraws only while the knob is over a mark, or has just left one.
    private func knobMoved() {
        // Most files have no detected segment; skip the geometry queries on every tick.
        guard model.playbackIntro != nil || model.playbackOutro != nil else { return }
        let spans = spans
        guard !spans.isEmpty else { return }
        let slider = sliderRange
        let half = (slider.end - slider.start) / 2
        let center = track.x(at: gtk_range_get_value(cast(scale)))
        let knob = TimelineSpan(start: center - half, end: center + half)
        if SegmentMarks.knob(knob, touches: spans) || drawnKnob.map({ SegmentMarks.knob($0, touches: spans) }) == true {
            gtk_widget_queue_draw(area)
        }
    }

    private func draw(_ context: OpaquePointer?) {
        let knob = sliderRange
        drawnKnob = knob
        let dashes = SegmentMarks.dashes(along: spans, leaving: knob)
        guard let context, !dashes.isEmpty else { return }
        // The scale may sit lower than the area, e.g. centered in a taller bar; draw in the scale's coordinates.
        var origin = graphene_point_t(), offset = graphene_point_t()
        guard gtk_widget_compute_point(scale, area, &origin, &offset) != 0 else { return }
        cairo_translate(context, Double(offset.x), Double(offset.y))
        var trough = GdkRectangle()
        gtk_range_get_range_rect(cast(scale), &trough)
        var color = GdkRGBA()
        gtk_widget_get_color(area, &color)
        cairo_set_source_rgba(context, Double(color.red), Double(color.green), Double(color.blue), Double(color.alpha))
        for dash in dashes {
            cairo_rectangle(context, dash.start, Double(trough.y), dash.end - dash.start, Double(trough.height))
        }
        cairo_fill(context)
    }
}
