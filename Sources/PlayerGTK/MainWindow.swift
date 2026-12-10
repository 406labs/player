import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerEngine
import PlayerPresentation

/// The single application window: recent files, and the player once a file opens.
final class MainWindow {
    let window: Widget
    private let model: PlayerModel?
    private let engine: MPVEngine?
    private let navigation: Widget
    private let toasts: Widget
    private var history: HistoryPage?
    private var playerPage: UnsafeMutablePointer<AdwNavigationPage>?
    private var playerToolbar: Widget?
    private var videoBox: Widget?
    private var overlay: Widget?
    private var controls: ControlsBar?
    private var controlsRevealer: Widget?
    private var indicator: IndicatorOverlay?
    private var nextFileBar: Widget?
    private var nextFileLabel: Widget?
    private var video: VideoArea?
    private var hideControls: SchedulerToken?
    private var showingPlayer = false

    init(application: UnsafeMutablePointer<AdwApplication>, environment: PlatformEnvironment) {
        window = adw_application_window_new(cast(application))
        gtk_window_set_title(cast(window), "Player")
        gtk_window_set_default_size(cast(window), 960, 600)
        navigation = adw_navigation_view_new()
        toasts = adw_toast_overlay_new()
        adw_toast_overlay_set_child(cast(toasts), navigation)
        adw_application_window_set_content(cast(window), toasts)
        // GTK adopts the user's locale at startup; mpv refuses to start unless numbers use "C".
        setlocale(LC_NUMERIC, "C")
        engine = try? MPVEngine(scheduler: GLibScheduler.shared)
        model = engine.map {
            PlayerModel(environment: environment, settings: PlaybackPreferences(), engine: $0)
        }
        guard let model, let engine else {
            let status = adw_status_page_new()!
            adw_status_page_set_title(cast(status), "Playback Unavailable")
            adw_status_page_set_description(cast(status), "The playback engine could not start.")
            adw_navigation_view_add(cast(navigation), adw_navigation_page_new(status, "Player"))
            return
        }
        let history = HistoryPage(model: model) { [weak self] in self?.chooseFile() }
        self.history = history
        adw_navigation_view_add(cast(navigation), history.page)
        buildPlayerPage(model: model, engine: engine)
        // The back button and Alt+Left pop the player; saving and resetting go through the model.
        onPointerSignal(raw(navigation), "popped") { [weak self] _ in
            guard let self, let model = self.model else { return }
            self.showingPlayer = false
            if model.media != nil { model.showHistory() }
        }
        installShortcuts(model: model)
        installDrop(model: model)
        bind(model: model)
    }

    func present() { gtk_window_present(cast(window)) }

    func open(_ url: URL) { model?.open(url) }

    /// Saves progress and stops playback; the main loop is ending, so nothing waits.
    func shutdown() {
        guard let model else { return }
        var finished = false
        model.shutdown { finished = true }
        // Finder tracking is a no-op on Linux, so this completes at once; spin briefly otherwise.
        let deadline = Date().addingTimeInterval(2)
        while !finished && Date() < deadline { g_main_context_iteration(nil, 0) }
    }

    func setTitle(_ title: String) {
        gtk_window_set_title(cast(window), title)
        if let playerPage { adw_navigation_page_set_title(playerPage, title) }
    }

    // MARK: - Player page

    private func buildPlayerPage(model: PlayerModel, engine: MPVEngine) {
        let video = VideoArea(engine: engine)
        video.onError = { [weak self] message in self?.showVideoError(message) }
        self.video = video
        let controls = ControlsBar(model: model)
        controls.onToggleFullscreen = { [weak self] in self?.toggleFullscreen() }
        controls.onActivity = { [weak self] in self?.revealControls() }
        self.controls = controls

        let nextLabel = UI.label("", classes: ["heading"])
        gtk_widget_set_hexpand(nextLabel, 1); gtk_label_set_xalign(cast(nextLabel), 0)
        let nextBox = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [
            nextLabel,
            UI.textButton("Back to History") { [weak model] in
                guard let model, let prompt = model.nextFilePrompt else { return }
                model.respondToNextFile(prompt, loadNext: false, remember: false)
            },
            UI.textButton("Load Next", classes: ["suggested-action"]) { [weak model] in
                guard let model, let prompt = model.nextFilePrompt else { return }
                model.respondToNextFile(prompt, loadNext: true, remember: false)
            }
        ])
        gtk_widget_add_css_class(nextBox, "toolbar")
        let nextBar = gtk_revealer_new()!
        gtk_revealer_set_child(cast(nextBar), nextBox)
        nextFileBar = nextBar; nextFileLabel = nextLabel

        let box = UI.box(GTK_ORIENTATION_VERTICAL, [nextBar, video.widget, controls.widget])
        videoBox = box
        let overlay = gtk_overlay_new()!
        gtk_overlay_set_child(cast(overlay), box)
        self.overlay = overlay
        let indicator = IndicatorOverlay()
        gtk_overlay_add_overlay(cast(overlay), indicator.widget)
        self.indicator = indicator
        let revealer = gtk_revealer_new()!
        gtk_revealer_set_transition_type(cast(revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE)
        gtk_widget_set_valign(revealer, GTK_ALIGN_END)
        gtk_overlay_add_overlay(cast(overlay), revealer)
        controlsRevealer = revealer
        let motion = gtk_event_controller_motion_new()
        onMotion(raw(motion)) { [weak self] in self?.revealControls() }
        gtk_widget_add_controller(overlay, motion)

        let toolbar = adw_toolbar_view_new()!
        adw_toolbar_view_add_top_bar(cast(toolbar), adw_header_bar_new())
        adw_toolbar_view_set_content(cast(toolbar), overlay)
        playerToolbar = toolbar
        let page = adw_navigation_page_new(toolbar, "Player")!
        // Keep the page (and its GL area) alive while it is off screen.
        g_object_ref_sink(gpointer(page))
        playerPage = page
        onPointerSignal(raw(window), "notify::fullscreened") { [weak self] _ in self?.fullscreenChanged() }
    }

    private func showVideoError(_ message: String) {
        guard let playerToolbar else { return }
        let status = adw_status_page_new()!
        adw_status_page_set_icon_name(cast(status), "dialog-error-symbolic")
        adw_status_page_set_title(cast(status), "Video Can't Be Shown")
        adw_status_page_set_description(cast(status), message)
        let back = UI.textButton("Back to History", classes: ["pill"]) { [weak self] in
            self?.model?.showHistory()
        }
        gtk_widget_set_halign(back, GTK_ALIGN_CENTER)
        adw_status_page_set_child(cast(status), back)
        adw_toolbar_view_set_content(cast(playerToolbar), status)
    }

    private func showPlayer(_ show: Bool) {
        guard let playerPage, show != showingPlayer else { return }
        showingPlayer = show
        if show { adw_navigation_view_push(cast(navigation), playerPage) }
        else { adw_navigation_view_pop(cast(navigation)) }
    }

    // MARK: - Fullscreen

    private var isFullscreen: Bool { gtk_window_is_fullscreen(cast(window)) != 0 }

    private func toggleFullscreen() {
        guard model?.media != nil || isFullscreen else { return }
        if isFullscreen { gtk_window_unfullscreen(cast(window)) } else { gtk_window_fullscreen(cast(window)) }
    }

    /// Windowed, the controls sit below the video; fullscreen, they overlay it and hide when idle.
    private func fullscreenChanged() {
        guard let controls, let videoBox, let controlsRevealer, let playerToolbar else { return }
        let fullscreen = isFullscreen
        model?.isFullscreen = fullscreen
        adw_toolbar_view_set_reveal_top_bars(cast(playerToolbar), fullscreen ? 0 : 1)
        g_object_ref(gpointer(controls.widget))
        if let parent = gtk_widget_get_parent(controls.widget) {
            if parent == videoBox { gtk_box_remove(cast(videoBox), controls.widget) }
            else { gtk_revealer_set_child(cast(controlsRevealer), nil) }
        }
        if fullscreen {
            gtk_revealer_set_child(cast(controlsRevealer), controls.widget)
            gtk_widget_add_css_class(controls.widget, "osd")
            revealControls()
        } else {
            gtk_widget_remove_css_class(controls.widget, "osd")
            UI.append(videoBox, controls.widget)
            hideControls?.cancel()
            gtk_widget_set_cursor_from_name(overlay, nil)
        }
        g_object_unref(gpointer(controls.widget))
    }

    private func revealControls() {
        guard isFullscreen, let controlsRevealer else { return }
        gtk_revealer_set_reveal_child(cast(controlsRevealer), 1)
        gtk_widget_set_cursor_from_name(overlay, nil)
        hideControls?.cancel()
        hideControls = GLibScheduler.shared.schedule(after: 3) { [weak self] in self?.hideIdleControls() }
    }

    private func hideIdleControls() {
        guard isFullscreen, let controls, let controlsRevealer else { return }
        // Hovering, scrubbing or an open track menu keeps the controls up.
        if controls.hovered || controls.menuOpen || model?.isSeeking == true { revealControls(); return }
        gtk_revealer_set_reveal_child(cast(controlsRevealer), 0)
        gtk_widget_set_cursor_from_name(overlay, "none")
    }

    // MARK: - Input

    private func installShortcuts(model: PlayerModel) {
        let controller = gtk_shortcut_controller_new()
        gtk_event_controller_set_propagation_phase(controller, GTK_PHASE_CAPTURE)
        let window = self.window
        // Typing in a text field must not trigger playback shortcuts.
        let typing = {
            guard let focus = gtk_window_get_focus(cast(window)) else { return false }
            return g_type_check_instance_is_a(UnsafeMutablePointer<GTypeInstance>(OpaquePointer(focus)), gtk_editable_get_type()) != 0
        }
        func add(_ trigger: String, _ action: @escaping () -> Void) {
            addShortcut(controller, trigger) { [weak self] in
                guard !typing() else { return false }
                action(); self?.revealControls(); return true
            }
        }
        add("space") { [weak model] in model?.togglePause() }
        add("Left") { [weak model] in model?.skip(-5) }
        add("Right") { [weak model] in model?.skip(5) }
        add("Up") { [weak model] in if let model { model.volume = min(100, model.volume + 5) } }
        add("Down") { [weak model] in if let model { model.volume = max(0, model.volume - 5) } }
        add("m") { [weak model] in model?.toggleMute() }
        add("f") { [weak self] in self?.toggleFullscreen() }
        add("<Control>o") { [weak self] in self?.chooseFile() }
        add("<Alt>Left") { [weak model] in if model?.media != nil { model?.showHistory() } }
        add("<Control>q") { gtk_window_close(cast(window)) }
        add("<Control>w") { gtk_window_close(cast(window)) }
        addShortcut(controller, "Escape") { [weak self] in
            guard let self, self.isFullscreen else { return false }
            gtk_window_unfullscreen(cast(self.window)); return true
        }
        gtk_widget_add_controller(window, controller)
    }

    private func installDrop(model: PlayerModel) {
        let target = gtk_drop_target_new(g_file_get_type(), GDK_ACTION_COPY)
        onDrop(raw(target)) { [weak model] value in
            guard let value, let file = g_value_get_object(value), let path = g_file_get_path(OpaquePointer(file)) else { return false }
            defer { g_free(path) }
            model?.open(URL(fileURLWithPath: String(cString: path)))
            return true
        }
        gtk_widget_add_controller(window, target)
    }

    private func chooseFile() { model?.openPanel() }

    // MARK: - Model state

    private func bind(model: PlayerModel) {
        let bridge = ObservationBridge(scheduler: GLibScheduler.shared)
        bridge.bind({ [weak model] in model?.media }) { [weak self] media in
            self?.showPlayer(media != nil)
            if media == nil, let self, self.isFullscreen { gtk_window_unfullscreen(cast(self.window)) }
        }
        bridge.bind({ [weak model] in model?.indicator }) { [weak self] indicator in
            self?.indicator?.update(indicator)
        }
        bridge.bind({ [weak model] in model?.notice }) { [weak self, weak model] notice in
            guard let self, let notice else { return }
            adw_toast_overlay_add_toast(cast(self.toasts), adw_toast_new(notice))
            model?.notice = nil
        }
        bridge.bind({ [weak model] in model?.nextFilePrompt?.next.deletingPathExtension().lastPathComponent }) { [weak self] next in
            guard let self, let nextFileBar = self.nextFileBar, let nextFileLabel = self.nextFileLabel else { return }
            if let next { gtk_label_set_text(cast(nextFileLabel), "Up next: \(next)") }
            gtk_revealer_set_reveal_child(cast(nextFileBar), next == nil ? 0 : 1)
        }
    }
}
