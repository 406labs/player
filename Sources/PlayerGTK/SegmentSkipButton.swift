import CAdwaita
import CGtk4
import PlayerCore
import PlayerPresentation

/// What the skip button says for the segment under the playhead, worded as on macOS.
struct SegmentSkipText: Equatable {
    let kind: EpisodeSegmentKind
    var title: String { "Skip \(kind.title)" }
    var tooltip: String { "Skip \(kind.title) (I)" }
    /// The button's right-click item.
    var dismiss: String { "Dismiss this \(kind.rawValue)" }

    /// The text for the segment that can be skipped now, or nil when the button is hidden.
    static func current(_ model: PlayerModel) -> SegmentSkipText? { model.skippableSegment.map(SegmentSkipText.init) }
}

/// "Skip Intro" or "Skip Outro" at the video's bottom-end corner while playback is inside a detected segment.
/// A right-click offers to dismiss the segment for the file. It never takes keyboard focus, so Space
/// keeps playing and pausing after a click; the I key and the main menu skip from the keyboard.
final class SegmentSkipButton {
    let widget: Widget
    private let content: Widget
    private let model: PlayerModel
    private let popover: Widget
    private var shown: SegmentSkipText?
    private var progress: SchedulerToken?
    /// The same corner inset as the Mac button.
    private static let inset: Int32 = 24

    init(model: PlayerModel) {
        self.model = model
        content = adw_button_content_new()!
        adw_button_content_set_icon_name(cast(content), "media-skip-forward-symbolic")
        let button = gtk_button_new()!
        gtk_button_set_child(cast(button), content)
        gtk_widget_add_css_class(button, "osd")
        gtk_widget_set_focusable(button, 0)
        gtk_widget_set_focus_on_click(button, 0)
        gtk_widget_set_halign(button, GTK_ALIGN_END)
        gtk_widget_set_valign(button, GTK_ALIGN_END)
        gtk_widget_set_margin_end(button, Self.inset)
        gtk_widget_set_margin_bottom(button, Self.inset)
        gtk_widget_set_visible(button, 0)
        widget = button
        popover = UI.contextPopover(on: button)
        onSignal(raw(button), "clicked") { [weak self] in
            guard let self, let kind = self.shown?.kind else { return }
            self.model.skipSegment(kind)
        }
        installDismissal()
        bind()
    }

    /// Keeps the button clear of controls that float over the bottom of the video, `height` tall; 0 when there are none.
    func avoidControls(height: Int32) {
        gtk_widget_set_margin_bottom(widget, height > 0 ? max(Self.inset, height + 16) : Self.inset)
    }

    private func installDismissal() {
        let group = g_simple_action_group_new()!
        addAction("dismiss", to: OpaquePointer(group)) { [weak self] _ in
            guard let self, let kind = self.shown?.kind else { return }
            self.model.dismissSegment(kind)
        }
        gtk_widget_insert_action_group(widget, "skip", OpaquePointer(group))
        g_object_unref(gpointer(group))

        let click = gtk_gesture_click_new()
        gtk_gesture_single_set_button(cast(click), guint(GDK_BUTTON_SECONDARY))
        gtk_event_controller_set_propagation_phase(cast(click), GTK_PHASE_CAPTURE)
        onClickAt(raw(click), "pressed") { [weak self] x, y in
            gtk_gesture_set_state(cast(click), GTK_EVENT_SEQUENCE_CLAIMED)
            self?.showMenu(x: x, y: y)
        }
        gtk_widget_add_controller(widget, cast(click))
    }

    private func showMenu(x: Double, y: Double) {
        guard let shown else { return }
        let menu = g_menu_new()!
        g_menu_append(menu, shown.dismiss, "skip.dismiss")
        gtk_popover_menu_set_menu_model(cast(popover), cast(menu))
        g_object_unref(gpointer(menu))
        UI.popup(popover, x: x, y: y)
    }

    /// The playhead's position is not observed, so playback progress refreshes the button too.
    private func bind() {
        ObservationBridge(scheduler: GLibScheduler.shared).bind({ [weak model] in
            model.flatMap(SegmentSkipText.current)
        }) { [weak self] text in self?.show(text) }
        progress = model.playbackProgress.changed.subscribe { [weak self] in
            guard let self else { return }
            self.show(SegmentSkipText.current(self.model))
        }
    }

    private func show(_ text: SegmentSkipText?) {
        guard text != shown else { return }
        shown = text
        if let text {
            adw_button_content_set_label(cast(content), text.title)
            gtk_widget_set_tooltip_text(widget, text.tooltip)
        }
        gtk_widget_set_visible(widget, text == nil ? 0 : 1)
    }
}
