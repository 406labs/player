import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerPresentation

/// The episode sidebar toggle, play/pause, the seek timeline with elapsed and total time, volume and mute,
/// audio and subtitle track menus, and the fullscreen toggle.
final class ControlsBar {
    let widget: Widget
    private let model: PlayerModel
    private let episodesButton: Widget
    private let playButton: Widget
    private let elapsed: Widget
    private let total: Widget
    private let timeline: Widget
    private let bookmarks: TimelineBookmarks
    private let segments: TimelineSegments
    private let muteButton: Widget
    private let volume: Widget
    private let audioMenu: Widget
    private let subtitleMenu: Widget
    private(set) var hovered = false
    private var clock: SchedulerToken?
    var onToggleFullscreen: (() -> Void)?
    var onActivity: (() -> Void)?

    var menuOpen: Bool {
        gtk_menu_button_get_active(cast(audioMenu)) != 0 || gtk_menu_button_get_active(cast(subtitleMenu)) != 0
            || bookmarks.menuOpen
    }

    init(model: PlayerModel) {
        self.model = model
        episodesButton = gtk_toggle_button_new()
        gtk_button_set_icon_name(cast(episodesButton), "sidebar-show-symbolic")
        gtk_widget_add_css_class(episodesButton, "flat")
        gtk_widget_set_tooltip_text(episodesButton, "Episodes (Ctrl+E)")
        UI.setAccessibleLabel(episodesButton, "Episodes (Ctrl+E)")
        playButton = UI.iconButton("media-playback-start-symbolic", tooltip: "Play (Space)") { [weak model] in model?.togglePause() }
        elapsed = UI.label("0:00", classes: ["numeric", "caption"])
        total = UI.label("0:00", classes: ["numeric", "caption", "dim-label"])
        timeline = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 1, 1)
        gtk_scale_set_draw_value(cast(timeline), 0)
        gtk_widget_set_hexpand(timeline, 1)
        UI.setAccessibleLabel(timeline, "Timeline")
        bookmarks = TimelineBookmarks(scale: timeline, model: model)
        segments = TimelineSegments(scale: timeline, model: model)
        muteButton = UI.iconButton("audio-volume-high-symbolic", tooltip: "Mute (M)") { [weak model] in model?.toggleMute() }
        volume = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1)
        gtk_scale_set_draw_value(cast(volume), 0)
        gtk_widget_set_size_request(volume, 96, -1)
        UI.setAccessibleLabel(volume, "Volume")
        audioMenu = gtk_menu_button_new()
        gtk_menu_button_set_icon_name(cast(audioMenu), "audio-x-generic-symbolic")
        gtk_widget_set_tooltip_text(audioMenu, "Audio track")
        UI.setAccessibleLabel(audioMenu, "Audio track")
        subtitleMenu = gtk_menu_button_new()
        gtk_menu_button_set_icon_name(cast(subtitleMenu), "media-view-subtitles-symbolic")
        gtk_widget_set_tooltip_text(subtitleMenu, "Subtitles")
        UI.setAccessibleLabel(subtitleMenu, "Subtitles")
        for menu in [audioMenu, subtitleMenu] { gtk_widget_add_css_class(menu, "flat") }
        let fullscreen = UI.iconButton("view-fullscreen-symbolic", tooltip: "Fullscreen (F)") {}
        widget = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 6, [episodesButton, playButton, elapsed, segments.widget, total,
                                                                muteButton, volume, audioMenu, subtitleMenu, fullscreen])
        gtk_widget_add_css_class(widget, "toolbar")
        gtk_widget_set_margin_start(widget, 6); gtk_widget_set_margin_end(widget, 6)
        onSignal(raw(fullscreen), "clicked") { [weak self] in self?.onToggleFullscreen?() }
        onSignal(raw(episodesButton), "toggled") { [weak self] in
            guard let self else { return }
            let active = gtk_toggle_button_get_active(cast(self.episodesButton)) != 0
            // Showing the sidebar re-reads the folder, so only a real change reaches the model.
            if self.model.showEpisodes != active { self.model.showEpisodes = active }
        }
        wireTimeline()
        onChangeValue(raw(volume)) { [weak model] value in model?.volume = min(100, max(0, value)); return false }
        let motion = gtk_event_controller_motion_new()
        onEnter(raw(motion)) { [weak self] in self?.hovered = true; self?.onActivity?() }
        onSignal(raw(motion), "leave") { [weak self] in self?.hovered = false; self?.onActivity?() }
        gtk_widget_add_controller(widget, motion)
        bind()
    }

    private func wireTimeline() {
        // Pressing starts a scrub, so dragging previews frames without queuing seeks.
        // Raw button events, not a gesture: the scale claims the pointer, which cancels
        // other gestures before they report the release and left the player stuck scrubbing.
        let buttons = gtk_event_controller_legacy_new()
        gtk_event_controller_set_propagation_phase(buttons, GTK_PHASE_CAPTURE)
        onLegacyEvent(raw(buttons)) { [weak model] event in
            guard let event else { return false }
            let type = gdk_event_get_event_type(event)
            // Only the primary button scrubs; a right-click opens the bookmark menu.
            guard type == GDK_BUTTON_PRESS || type == GDK_BUTTON_RELEASE,
                  gdk_button_event_get_button(event) == guint(GDK_BUTTON_PRIMARY) else { return false }
            model?.setScrubbing(type == GDK_BUTTON_PRESS)
            return false
        }
        gtk_widget_add_controller(timeline, buttons)
        onChangeValue(raw(timeline)) { [weak model] value in model?.scrub(to: value); return false }
    }

    private func bind() {
        let bridge = ObservationBridge(scheduler: GLibScheduler.shared)
        bridge.bind({ [weak model] in model?.showEpisodes ?? false }) { [weak self] show in
            guard let self else { return }
            gtk_toggle_button_set_active(cast(self.episodesButton), show ? 1 : 0)
        }
        bridge.bind({ [weak model] in model?.paused ?? true }) { [weak self] paused in
            guard let self else { return }
            gtk_button_set_icon_name(cast(self.playButton), paused ? "media-playback-start-symbolic" : "media-playback-pause-symbolic")
            gtk_widget_set_tooltip_text(self.playButton, paused ? "Play (Space)" : "Pause (Space)")
            UI.setAccessibleLabel(self.playButton, paused ? "Play" : "Pause")
        }
        bridge.bind({ [weak model] in model?.duration ?? 0 }) { [weak self] duration in
            guard let self else { return }
            gtk_range_set_range(cast(self.timeline), 0, max(1, duration))
            gtk_label_set_text(cast(self.total), clockTime(duration))
        }
        clock = model.playbackProgress.changed.subscribe { [weak self] in self?.showPosition() }
        showPosition()
        bridge.bind({ [weak model] in model?.volume ?? 0 }) { [weak self] volume in
            guard let self else { return }
            gtk_range_set_value(cast(self.volume), volume)
            gtk_button_set_icon_name(cast(self.muteButton), volume == 0 ? "audio-volume-muted-symbolic" : "audio-volume-high-symbolic")
            UI.setAccessibleLabel(self.muteButton, volume == 0 ? "Unmute" : "Mute")
        }
        bridge.bind({ [weak model] in (model?.tracks ?? [], model?.selectedAudioID ?? 0, model?.selectedSubtitleID ?? 0) }) { [weak self] _ in
            self?.rebuildMenus()
        }
        // A scrub from elsewhere (a timeline) can end while paused, with no progress update after it.
        bridge.bind({ [weak model] in model?.isSeeking ?? false }) { [weak self] seeking in
            if !seeking { self?.showPosition() }
        }
    }

    private func showPosition() {
        let position = model.playbackProgress.position
        gtk_label_set_text(cast(elapsed), clockTime(position))
        // Don't fight the pointer while the user drags the timeline.
        if !model.isSeeking { gtk_range_set_value(cast(timeline), position) }
    }

    private func rebuildMenus() {
        let audio = model.audioTracks.map { (id: $0.id, title: $0.title) }
        gtk_menu_button_set_popover(cast(audioMenu), menu(audio, selected: model.selectedAudioID, empty: "No audio tracks") { [weak model] in
            model?.chooseAudio($0)
        })
        gtk_widget_set_sensitive(audioMenu, audio.count > 1 ? 1 : 0)
        let subtitles = [(id: 0, title: "Off")] + model.subtitleTracks.map { (id: $0.id, title: $0.title) }
        let subtitlePopover = menu(subtitles, selected: model.selectedSubtitleID, empty: "") { [weak model] in
            model?.chooseSubtitle($0)
        }
        // Subtitle timing opens from the captions menu as on macOS, below the track choices.
        if let list = gtk_popover_get_child(cast(subtitlePopover)) {
            UI.append(list, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL))
            let timing = UI.textButton(SubtitleTimingText.menuItem, classes: ["flat"]) { [weak model] in
                gtk_popover_popdown(cast(subtitlePopover))
                model?.showSubtitles = true
            }
            UI.append(list, timing)
        }
        gtk_menu_button_set_popover(cast(subtitleMenu), subtitlePopover)
        gtk_widget_set_sensitive(subtitleMenu, subtitles.count > 1 ? 1 : 0)
    }

    private func menu(_ items: [(id: Int, title: String)], selected: Int, empty: String,
                      choose: @escaping (Int) -> Void) -> Widget {
        let list = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 2)
        if items.isEmpty { UI.append(list, UI.label(empty, classes: ["dim-label"])) }
        let popover = gtk_popover_new()!
        for item in items {
            let check = gtk_image_new_from_icon_name("object-select-symbolic")!
            gtk_widget_set_opacity(check, item.id == selected ? 1 : 0)
            let row = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [check, UI.label(item.title)])
            let button = gtk_button_new()!
            gtk_button_set_child(cast(button), row)
            gtk_widget_add_css_class(button, "flat")
            let id = item.id
            onSignal(raw(button), "clicked") {
                gtk_popover_popdown(cast(popover))
                choose(id)
            }
            UI.append(list, button)
        }
        gtk_popover_set_child(cast(popover), list)
        return popover
    }
}
