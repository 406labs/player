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
    /// The settings the model reads; Settings and the main menu change them.
    private let preferences = PlaybackPreferences()
    /// The theme and light or dark appearance, applied across the app by `themeStyle`.
    private let themes = ThemePreferences()
    private var themeStyle: ThemeStyle?
    /// The intro and outro fingerprint store, measured and trimmed for Settings.
    private let fingerprints: FingerprintStorage
    /// Whether video is drawn by llvmpipe, which Settings explains next to the quality choice.
    private let softwareRendering: Bool
    private let engine: MPVEngine?
    private let navigation: Widget
    private let toasts: Widget
    private var history: HistoryPage?
    private var playerPage: UnsafeMutablePointer<AdwNavigationPage>?
    private var playerToolbar: Widget?
    /// Holds the player and the error shown when video can't be shown, so the error never
    /// destroys the player widgets that bindings and callbacks still refer to.
    private var playerStack: Widget?
    private var videoErrorPage: Widget?
    private var videoBox: Widget?
    private var overlay: Widget?
    private var episodes: EpisodeSidebar?
    private var subtitleTiming: SubtitleTimingPanel?
    private var visualSync: VisualSubtitleDrawer?
    private var clipPanel: ClipTrimPanel?
    private var controls: ControlsBar?
    private var controlsRevealer: Widget?
    private var indicator: IndicatorOverlay?
    private var skipButton: SegmentSkipButton?
    /// Keeps the skip command's enabled state current as the playhead moves.
    private var skipProgress: SchedulerToken?
    private var nextFileBar: Widget?
    private var nextFileLabel: Widget?
    private var video: VideoArea?
    private var hideControls: SchedulerToken?
    private var showingPlayer = false
    private var shutDown = false
    private var timeDialog: TimeDialog?
    private var shortcutsDialog: ShortcutsDialog?
    private var settingsDialog: SettingsDialog?
    /// The window's `GAction` for each command, by command id.
    private var actions: [String: OpaquePointer] = [:]
    /// The main menu buttons of the history and player pages.
    private var menuButtons: [Widget] = []
    /// The video's right-click menu.
    private var contextMenu: Widget?

    init(application: UnsafeMutablePointer<AdwApplication>, environment: PlatformEnvironment) {
        window = adw_application_window_new(cast(application))
        gtk_window_set_title(cast(window), "Player")
        gtk_window_set_default_size(cast(window), 960, 600)
        navigation = adw_navigation_view_new()
        // Esc leaves fullscreen only, as on macOS; it never leaves the player.
        adw_navigation_view_set_pop_on_escape(cast(navigation), 0)
        toasts = adw_toast_overlay_new()
        adw_toast_overlay_set_child(cast(toasts), navigation)
        adw_application_window_set_content(cast(window), toasts)
        fingerprints = FingerprintStorage(directory: environment.storage.introCache, scheduler: GLibScheduler.shared)
        softwareRendering = environment.softwareRendering
        // GTK adopts the user's locale at startup; mpv refuses to start unless numbers use "C".
        setlocale(LC_NUMERIC, "C")
        engine = try? MPVEngine(scheduler: GLibScheduler.shared)
        let preferences = self.preferences
        model = engine.map {
            PlayerModel(environment: environment, settings: preferences, engine: $0)
        }
        followPreferences()
        guard let model, let engine else {
            let status = adw_status_page_new()!
            adw_status_page_set_title(cast(status), "Playback Unavailable")
            adw_status_page_set_description(cast(status), "The playback engine could not start.")
            adw_navigation_view_add(cast(navigation), adw_navigation_page_new(status, "Player"))
            return
        }
        let history = HistoryPage(model: model, menuButton: makeMenuButton()) { [weak self] in self?.chooseFile() }
        self.history = history
        adw_navigation_view_add(cast(navigation), history.page)
        buildPlayerPage(model: model, engine: engine)
        // The back button pops the player; saving and resetting go through the model.
        onPointerSignal(raw(navigation), "popped") { [weak self] _ in
            guard let self, let model = self.model else { return }
            self.showingPlayer = false
            if model.media != nil { model.showHistory() }
        }
        installCommands(model: model)
        let nextFile = PlayerMenus.installActions(on: OpaquePointer(window), model: model)
        PlayerMenus.followNextFileBehavior(nextFile, of: preferences, bridge: ObservationBridge(scheduler: GLibScheduler.shared))
        // Save while the widgets still exist: once the window is gone, history and playback
        // updates during the application's shutdown would reach destroyed widgets.
        onBoolSignal(raw(window), "close-request") { [weak self] in self?.shutdown(); return false }
        installShortcuts(model: model)
        installDrop(model: model)
        bind(model: model)
    }

    func present() { gtk_window_present(cast(window)) }

    /// The player model, for services outside the window; nil when the engine failed to start.
    var playerModel: PlayerModel? { model }

    func open(_ url: URL) { model?.open(url) }

    /// Saves progress and stops playback; the main loop is ending, so nothing waits.
    func shutdown() {
        guard let model, !shutDown else { return }
        shutDown = true
        var finished = false
        model.shutdown { finished = true }
        // Finder tracking is a no-op on Linux, so this completes at once; spin briefly otherwise.
        let deadline = Date().addingTimeInterval(2)
        while !finished && Date() < deadline { g_main_context_iteration(nil, 0) }
        // Foundation on Linux writes settings to disk only when asked.
        UserDefaults.standard.synchronize()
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

        // The skip button overlays the video only, so in a window it never covers the controls below it.
        let videoOverlay = gtk_overlay_new()!
        gtk_overlay_set_child(cast(videoOverlay), video.widget)
        gtk_widget_set_hexpand(videoOverlay, 1); gtk_widget_set_vexpand(videoOverlay, 1)
        let skipButton = SegmentSkipButton(model: model)
        gtk_overlay_add_overlay(cast(videoOverlay), skipButton.widget)
        self.skipButton = skipButton

        // Visual subtitle sync opens below the video, above the controls, apart from both side panels.
        let visualSync = VisualSubtitleDrawer(model: model)
        self.visualSync = visualSync
        let clipPanel = ClipTrimPanel(model: model)
        self.clipPanel = clipPanel
        let box = UI.box(GTK_ORIENTATION_VERTICAL, [nextBar, videoOverlay, visualSync.widget, clipPanel.widget, clipPanel.bar,
                                                    controls.widget])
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
        // Fullscreen controls float over the video only, so panels below it stay uncovered.
        gtk_overlay_add_overlay(cast(videoOverlay), revealer)
        controlsRevealer = revealer
        let motion = gtk_event_controller_motion_new()
        onMotion(raw(motion)) { [weak self] in self?.revealControls() }
        gtk_widget_add_controller(overlay, motion)

        installContextMenu(on: video.widget)
        let toolbar = adw_toolbar_view_new()!
        let header = adw_header_bar_new()!
        adw_header_bar_pack_end(cast(header), makeMenuButton())
        adw_toolbar_view_add_top_bar(cast(toolbar), header)
        // The sidebar wraps the overlay, so fullscreen's moving of the controls leaves it alone.
        let episodes = EpisodeSidebar(model: model, content: overlay)
        self.episodes = episodes
        // Subtitle timing sits on the other side, wrapping the episodes, so either can open beside the video.
        let timing = SubtitleTimingPanel(model: model, content: episodes.widget)
        subtitleTiming = timing
        let status = adw_status_page_new()!
        adw_status_page_set_icon_name(cast(status), "dialog-error-symbolic")
        adw_status_page_set_title(cast(status), "Video Can't Be Shown")
        let back = UI.textButton("Back to History", classes: ["pill"]) { [weak self] in
            self?.model?.showHistory()
        }
        gtk_widget_set_halign(back, GTK_ALIGN_CENTER)
        adw_status_page_set_child(cast(status), back)
        let stack = gtk_stack_new()!
        gtk_stack_add_child(cast(stack), timing.widget)
        gtk_stack_add_child(cast(stack), status)
        gtk_stack_set_visible_child(cast(stack), timing.widget)
        playerStack = stack; videoErrorPage = status
        adw_toolbar_view_set_content(cast(toolbar), stack)
        playerToolbar = toolbar
        let page = adw_navigation_page_new(toolbar, "Player")!
        // Keep the page (and its GL area) alive while it is off screen.
        g_object_ref_sink(gpointer(page))
        playerPage = page
        onPointerSignal(raw(window), "notify::fullscreened") { [weak self] _ in self?.fullscreenChanged() }
    }

    private func showVideoError(_ message: String) {
        guard let playerStack, let videoErrorPage else { return }
        adw_status_page_set_description(cast(videoErrorPage), message)
        gtk_stack_set_visible_child(cast(playerStack), videoErrorPage)
        RenderProbe.log("video error")
    }

    private func showPlayer(_ show: Bool) {
        guard let playerPage, show != showingPlayer else { return }
        showingPlayer = show
        if show {
            // A file opened after an error realizes the video area again and gets its own
            // chance to render; popping the page unrealized it.
            if let playerStack, let content = subtitleTiming?.widget { gtk_stack_set_visible_child(cast(playerStack), content) }
            adw_navigation_view_push(cast(navigation), playerPage)
        } else { adw_navigation_view_pop(cast(navigation)) }
    }

    // MARK: - Menus

    private func makeMenuButton() -> Widget {
        let button = gtk_menu_button_new()!
        gtk_menu_button_set_icon_name(cast(button), "open-menu-symbolic")
        gtk_menu_button_set_primary(cast(button), 1)
        gtk_widget_set_tooltip_text(button, "Main Menu")
        menuButtons.append(button)
        return button
    }

    /// A right-click on the video opens the main menu at the pointer, in a window or fullscreen.
    private func installContextMenu(on video: Widget) {
        let popover = UI.contextPopover(on: video)
        contextMenu = popover
        // The video, and the popover with it, is destroyed when an error page replaces it.
        onSignal(raw(popover), "destroy") { [weak self] in self?.contextMenu = nil }
        let click = gtk_gesture_click_new()
        gtk_gesture_single_set_button(cast(click), guint(GDK_BUTTON_SECONDARY))
        onClickAt(raw(click), "pressed") { x, y in UI.popup(popover, x: x, y: y) }
        gtk_widget_add_controller(video, cast(click))
    }

    /// Both menus show the same model, rebuilt when the file's bookmarks, chapters or detected segments change.
    private func showMenu(for model: PlayerModel) {
        let menu = PlayerMenus.menu(for: model)
        for button in menuButtons { gtk_menu_button_set_menu_model(cast(button), UnsafeMutablePointer(menu)) }
        if let contextMenu { gtk_popover_menu_set_menu_model(cast(contextMenu), UnsafeMutablePointer(menu)) }
        g_object_unref(gpointer(menu))
    }

    // MARK: - Fullscreen

    private var isFullscreen: Bool { gtk_window_is_fullscreen(cast(window)) != 0 }

    func toggleFullscreen() {
        guard model?.media != nil || isFullscreen else { return }
        if isFullscreen { gtk_window_unfullscreen(cast(window)) } else { gtk_window_fullscreen(cast(window)) }
    }

    func exitFullscreen() { if isFullscreen { gtk_window_unfullscreen(cast(window)) } }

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
            skipButton?.avoidControls(height: 0)
        }
        g_object_unref(gpointer(controls.widget))
    }

    private func revealControls() {
        guard isFullscreen, let controlsRevealer else { return }
        gtk_revealer_set_reveal_child(cast(controlsRevealer), 1)
        if let controls {
            var height: Int32 = 0
            gtk_widget_measure(controls.widget, GTK_ORIENTATION_VERTICAL, -1, nil, &height, nil, nil)
            skipButton?.avoidControls(height: height)
        }
        gtk_widget_set_cursor_from_name(overlay, nil)
        hideControls?.cancel()
        hideControls = GLibScheduler.shared.schedule(after: 3) { [weak self] in self?.hideIdleControls() }
    }

    private func hideIdleControls() {
        guard isFullscreen, let controls, let controlsRevealer else { return }
        // Hovering, scrubbing or an open menu keeps the controls up.
        let contextMenuOpen = contextMenu.map { gtk_widget_get_visible($0) != 0 } ?? false
        // So does an open subtitle timing panel, as on macOS.
        if controls.hovered || controls.menuOpen || contextMenuOpen || model?.isSeeking == true || model?.showSubtitles == true
            || model?.showVisualSubtitleSync == true || model?.showClipExport == true {
            revealControls(); return
        }
        gtk_revealer_set_reveal_child(cast(controlsRevealer), 0)
        skipButton?.avoidControls(height: 0)
        gtk_widget_set_cursor_from_name(overlay, "none")
    }

    // MARK: - Input

    /// Each command becomes a window action, so menus can name it as `win.<id>`.
    private func installCommands(model: PlayerModel) {
        for command in PlayerCommands.all {
            actions[command.id] = addAction(command.id, to: OpaquePointer(window)) { [weak self, weak model] _ in
                guard let self, let model else { return }
                PlayerCommands.run(command, model: model, window: self)
            }
        }
    }

    /// Keys go through the catalog in the capture phase, before any widget sees them.
    private func installShortcuts(model: PlayerModel) {
        let controller = gtk_shortcut_controller_new()
        gtk_event_controller_set_propagation_phase(controller, GTK_PHASE_CAPTURE)
        // Escape closes the clip panel before it can leave fullscreen, as on macOS.
        addShortcut(controller, "Escape") { [weak self, weak model] in
            guard let self, let model, adw_application_window_get_visible_dialog(cast(self.window)) == nil,
                  ClipPanelKeys.escapeClosesPanel(open: model.showClipExport, editing: self.editing,
                                                  visualDragging: self.visualSync?.isDragging == true,
                                                  fromWindow: self.fromWindow(controller)) else { return false }
            model.showClipExport = false
            return true
        }
        for command in PlayerCommands.all {
            for trigger in command.triggers {
                addShortcut(controller, trigger) { [weak self, weak model] in
                    guard let self, let model, self.acceptsKeys(trigger, from: controller) else { return false }
                    PlayerCommands.run(command, model: model, window: self)
                    self.revealControls()
                    return true
                }
            }
        }
        gtk_widget_add_controller(window, controller)
    }

    /// Shortcuts must not fire while the user types, while a dialog is up, or for keys meant for a popover.
    private func acceptsKeys(_ trigger: String, from controller: OpaquePointer?) -> Bool {
        if adw_application_window_get_visible_dialog(cast(window)) != nil { return false }
        if let visualSync, VisualSyncText.timelineClaims(trigger, focused: visualSync.ownsKeys, dragging: visualSync.isDragging) {
            return false
        }
        if let clipPanel, ClipPanelKeys.timelineClaims(trigger, focused: clipPanel.ownsKeys) { return false }
        if !fromWindow(controller) { return false }
        guard !PlayerCommands.firesWhileTyping(trigger) else { return true }
        return !editing
    }

    /// Whether the key event came from the window itself rather than a popover or menu on top of it.
    private func fromWindow(_ controller: OpaquePointer?) -> Bool {
        guard let event = gtk_event_controller_get_current_event(controller) else { return true }
        return gdk_event_get_surface(event) == gtk_native_get_surface(OpaquePointer(window))
    }

    /// Whether a text field has keyboard focus.
    private var editing: Bool {
        guard let focus = gtk_window_get_focus(cast(window)) else { return false }
        return g_type_check_instance_is_a(UnsafeMutablePointer<GTypeInstance>(OpaquePointer(focus)), gtk_editable_get_type()) != 0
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

    private func presentTimeDialog(model: PlayerModel, bookmarking: Bool) {
        guard timeDialog == nil else { return }
        let dialog = TimeDialog(model: model, bookmarking: bookmarking) { [weak self, weak model] in
            self?.timeDialog = nil
            model?.showJumpToTime = false
            model?.showBookmarkTime = false
        }
        timeDialog = dialog
        dialog.present(in: window)
    }

    // MARK: - Model state

    /// The app-wide effects of settings: the theme and the fingerprint budget, from launch on.
    private func followPreferences() {
        themeStyle = ThemeStyle(preferences: themes)
        let bridge = ObservationBridge(scheduler: GLibScheduler.shared)
        FingerprintLimit.follow(preferences, storage: fingerprints, bridge: bridge)
    }

    private func bind(model: PlayerModel) {
        let bridge = ObservationBridge(scheduler: GLibScheduler.shared)
        bridge.bind({ [weak model] in model?.media }) { [weak self] media in
            self?.showPlayer(media != nil)
            if media == nil, let self, self.isFullscreen { gtk_window_unfullscreen(cast(self.window)) }
        }
        bridge.bind({ [weak model] in (model?.showJumpToTime ?? false, model?.showBookmarkTime ?? false) }) { [weak self, weak model] jump, bookmark in
            guard let self, let model else { return }
            if jump || bookmark { self.presentTimeDialog(model: model, bookmarking: bookmark) }
            else { self.timeDialog?.close() }
        }
        bridge.bind({ [weak model] in PlayerCommands.all.map { command in model.map(command.isAvailable) ?? false } }) { [weak self] states in
            guard let self else { return }
            for (command, enabled) in zip(PlayerCommands.all, states) {
                if let action = self.actions[command.id] { g_simple_action_set_enabled(action, enabled ? 1 : 0) }
            }
        }
        // The playhead is not observed, so commands that depend on it follow playback progress.
        let followers = ["skip-segment", "clip-between-bookmarks"].compactMap(PlayerCommands.command)
        skipProgress = model.playbackProgress.changed.subscribe { [weak self, weak model] in
            guard let self, let model else { return }
            for command in followers {
                if let action = self.actions[command.id] { g_simple_action_set_enabled(action, command.isAvailable(model) ? 1 : 0) }
            }
        }
        bridge.bind({ [weak model] in
            _ = (model?.bookmarkList.items, model?.chapters, model?.introDismissed, model?.outroDismissed,
                 model?.playbackIntro, model?.playbackOutro)
        }) { [weak self, weak model] in
            guard let self, let model else { return }
            self.showMenu(for: model)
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

extension MainWindow: CommandWindow {
    func closeWindow() { gtk_window_close(cast(window)) }

    /// The application's shutdown saves progress, as closing the window does.
    func quit() { g_application_quit(cast(gtk_window_get_application(cast(window)))) }

    /// Opens Settings, or closes it when it is already up.
    func showSettings() {
        if let settingsDialog { settingsDialog.close(); return }
        let dialog = SettingsDialog(preferences: preferences, themes: themes, storage: fingerprints,
                                    softwareRendering: softwareRendering) { [weak self] in self?.settingsDialog = nil }
        settingsDialog = dialog
        dialog.present(in: window)
    }

    /// Opens the keyboard shortcuts dialog, or closes it when it is already up.
    func showShortcuts() {
        if let shortcutsDialog { shortcutsDialog.close(); return }
        let dialog = ShortcutsDialog { [weak self] in self?.shortcutsDialog = nil }
        shortcutsDialog = dialog
        dialog.present(in: window)
    }
}
