import CAdwaita
import CGtk4
import PlayerPresentation

/// Maps the model's SF Symbol names to symbolic icons that Adwaita ships.
enum IndicatorIcons {
    static let fallback = "dialog-information-symbolic"

    static let table: [String: String] = [
        "speaker.slash.fill": "audio-volume-muted-symbolic",
        "speaker.wave.2.fill": "audio-volume-high-symbolic",
        "scissors": "edit-cut-symbolic",
        "powerplug.fill": "battery-full-charging-symbolic",
        "leaf.fill": "power-profile-power-saver-symbolic",
        "forward.end": "media-skip-forward-symbolic",
        "backward.end": "media-skip-backward-symbolic",
        "forward.end.fill": "media-skip-forward-symbolic",
        "backward.end.fill": "media-skip-backward-symbolic",
        "folder.badge.questionmark": "folder-symbolic",
        "captions.bubble": "media-view-subtitles-symbolic",
        "waveform": "audio-x-generic-symbolic",
        "bookmark.slash": "edit-delete-symbolic",
        "bookmark.fill": "user-bookmarks-symbolic",
        "bookmark": "bookmark-new-symbolic",
        "pause.fill": "media-playback-pause-symbolic",
        "play.fill": "media-playback-start-symbolic",
        "forward.fill": "media-seek-forward-symbolic",
        "backward.fill": "media-seek-backward-symbolic",
    ]

    static func name(for symbol: String) -> String { table[symbol] ?? fallback }
}

/// The centered on-screen indicator shown over the video; it never takes pointer input.
final class IndicatorOverlay {
    let widget: Widget
    private let icon: Widget
    private let text: Widget
    private let level: Widget
    private let detail: Widget

    init() {
        icon = gtk_image_new()!
        gtk_image_set_pixel_size(cast(icon), 32)
        text = UI.label("", classes: ["title-3"])
        detail = UI.label("", classes: ["dim-label"])
        level = gtk_level_bar_new()!
        gtk_level_bar_set_max_value(cast(level), 1)
        gtk_widget_set_size_request(level, 160, -1)
        let content = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 8, [icon, text, level, detail])
        gtk_widget_add_css_class(content, "osd")
        gtk_widget_add_css_class(content, "toolbar")
        gtk_widget_set_size_request(content, 200, -1)
        for child in [icon, text, level, detail] { gtk_widget_set_halign(child, GTK_ALIGN_CENTER) }
        let revealer = gtk_revealer_new()!
        gtk_revealer_set_transition_type(cast(revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE)
        gtk_revealer_set_child(cast(revealer), content)
        gtk_widget_set_halign(revealer, GTK_ALIGN_CENTER)
        gtk_widget_set_valign(revealer, GTK_ALIGN_CENTER)
        gtk_widget_set_can_target(revealer, 0)
        widget = revealer
    }

    /// Shows the indicator, or fades it out when `indicator` is nil.
    func update(_ indicator: PlaybackIndicator?) {
        guard let indicator else { gtk_revealer_set_reveal_child(cast(widget), 0); return }
        gtk_image_set_from_icon_name(cast(icon), IndicatorIcons.name(for: indicator.symbol))
        gtk_label_set_text(cast(text), indicator.text)
        if let progress = indicator.progress { gtk_level_bar_set_value(cast(level), min(max(progress, 0), 1)) }
        gtk_widget_set_visible(level, indicator.progress == nil ? 0 : 1)
        gtk_label_set_text(cast(detail), indicator.chapterName ?? "")
        gtk_widget_set_visible(detail, indicator.chapterName == nil ? 0 : 1)
        gtk_revealer_set_reveal_child(cast(widget), 1)
    }
}
