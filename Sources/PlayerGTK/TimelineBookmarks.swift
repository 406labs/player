import CGtk4
import Foundation
import PlayerCore
import PlayerPresentation

/// The span of the timeline that values map onto, in the timeline's own coordinates.
/// The tooltip and the right-click menu both read the pointer through it.
struct TimelineTrack: Equatable {
    /// Where time 0 sits.
    var start: Double
    /// How far the end of the file is from `start`.
    var length: Double
    var duration: Double
    /// The same tolerance as the Mac timeline.
    static let nearDistance = 5.0

    func time(at x: Double) -> Double {
        guard duration > 0 else { return 0 }
        return max(0, min(1, (x - start) / max(1, length))) * duration
    }

    func x(at time: Double) -> Double { start + length * time / duration }

    /// The bookmark whose marker is under the pointer; the closest wins when markers crowd together.
    func bookmark(near x: Double, in bookmarks: [Bookmark]) -> Bookmark? {
        guard duration > 0 else { return nil }
        func distance(_ bookmark: Bookmark) -> Double { abs(self.x(at: bookmark.time) - x) }
        return bookmarks.filter { (0...duration).contains($0.time) && distance($0) <= Self.nearDistance }
            .min { distance($0) < distance($1) }
    }
}

/// Bookmark markers on the timeline, the time under the pointer as its tooltip,
/// and a right-click menu that adds, visits, edits or removes a bookmark.
final class TimelineBookmarks {
    private let scale: Widget
    private let model: PlayerModel
    private let popover: Widget
    /// The time the open menu acts on.
    private var menuTime = 0.0

    var menuOpen: Bool { gtk_widget_get_visible(popover) != 0 }

    init(scale: Widget, model: PlayerModel) {
        self.scale = scale
        self.model = model
        popover = gtk_popover_menu_new_from_model(nil)!
        gtk_popover_set_has_arrow(cast(popover), 0)
        gtk_widget_set_halign(popover, GTK_ALIGN_START)
        gtk_widget_set_parent(popover, scale)
        // The scale only unparents the children it made itself.
        onSignal(raw(scale), "destroy") { [popover] in gtk_widget_unparent(popover) }
        installActions()

        gtk_widget_set_has_tooltip(scale, 1)
        onQueryTooltip(raw(scale)) { [weak self] x in x.flatMap { self?.tooltip(at: $0) } }

        let click = gtk_gesture_click_new()
        gtk_gesture_single_set_button(cast(click), guint(GDK_BUTTON_SECONDARY))
        // Claimed before the scale's own gesture, so a right-click never moves the playhead.
        gtk_event_controller_set_propagation_phase(cast(click), GTK_PHASE_CAPTURE)
        onClickAt(raw(click), "pressed") { [weak self] x, y in
            gtk_gesture_set_state(cast(click), GTK_EVENT_SEQUENCE_CLAIMED)
            self?.showMenu(x: x, y: y)
        }
        gtk_widget_add_controller(scale, cast(click))

        ObservationBridge(scheduler: GLibScheduler.shared).bind({ [weak model] in
            (model?.bookmarkList.times ?? [], model?.duration ?? 0)
        }) { [weak self] times, duration in
            self?.mark(times, duration: duration)
        }
    }

    private func mark(_ times: [Double], duration: Double) {
        gtk_scale_clear_marks(cast(scale))
        guard duration > 0 else { return }
        for time in times where (0...duration).contains(time) {
            gtk_scale_add_mark(cast(scale), time, GTK_POS_BOTTOM, nil)
        }
    }

    /// The trough minus half the slider at each end: where the slider's center travels.
    private var track: TimelineTrack {
        var trough = GdkRectangle()
        gtk_range_get_range_rect(cast(scale), &trough)
        var sliderStart: Int32 = 0, sliderEnd: Int32 = 0
        gtk_range_get_slider_range(cast(scale), &sliderStart, &sliderEnd)
        let slider = Double(sliderEnd - sliderStart)
        return TimelineTrack(start: Double(trough.x) + slider / 2, length: Double(trough.width) - slider,
                             duration: model.duration)
    }

    private func tooltip(at x: Double) -> String? {
        guard model.canBookmark else { return nil }
        let track = track
        if let bookmark = track.bookmark(near: x, in: model.bookmarkList.items) { return model.bookmarkTitle(bookmark) }
        return clockTime(track.time(at: x))
    }

    private func installActions() {
        let group = g_simple_action_group_new()!
        let actions: [(String, (PlayerModel, Double) -> Void)] = [
            ("jump", { $0.jumpToBookmark($1) }),
            ("edit", { $0.beginEditingBookmark(at: $1) }),
            ("remove", { $0.removeBookmark(at: $1) }),
            ("add", { $0.addBookmark(at: $1) })
        ]
        for (name, run) in actions {
            let action = g_simple_action_new(name, nil)!
            onPointerSignal(raw(action), "activate") { [weak self] _ in
                guard let self else { return }
                run(self.model, self.menuTime)
            }
            g_action_map_add_action(OpaquePointer(group), action)
            g_object_unref(gpointer(action))
        }
        gtk_widget_insert_action_group(scale, "timeline", OpaquePointer(group))
        g_object_unref(gpointer(group))
    }

    /// Mirrors the Mac timeline's menu: a marker offers its bookmark, anywhere else offers a new one.
    private func showMenu(x: Double, y: Double) {
        guard model.canBookmark else { return }
        let track = track
        let menu = g_menu_new()!
        if let bookmark = track.bookmark(near: x, in: model.bookmarkList.items) {
            menuTime = bookmark.time
            g_menu_append(menu, "Go to Bookmark \(model.bookmarkClock(bookmark.time))", "timeline.jump")
            g_menu_append(menu, "Edit Bookmark…", "timeline.edit")
            g_menu_append(menu, "Remove Bookmark", "timeline.remove")
        } else {
            menuTime = track.time(at: x)
            g_menu_append(menu, "Bookmark \(clockTime(menuTime))", "timeline.add")
        }
        gtk_popover_menu_set_menu_model(cast(popover), cast(menu))
        g_object_unref(gpointer(menu))
        var point = GdkRectangle(x: Int32(x), y: Int32(y), width: 1, height: 1)
        gtk_popover_set_pointing_to(cast(popover), &point)
        gtk_popover_popup(cast(popover))
    }
}
