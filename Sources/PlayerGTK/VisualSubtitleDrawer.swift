import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerPresentation

/// The visual subtitle sync drawer's wording, the same as the macOS drawer's with Linux keys.
enum VisualSyncText {
    static let title = "Visual Subtitle Sync"
    static let noAudio = "No audio track"
    static let undo = "Undo shift", undoHelp = "Restore the timing before your last shift"
    static let close = "Close visual sync"
    static let earlier = "Earlier section", later = "Later section"
    static let center = "Center on cursor", centerHelp = "Show the current playback position in the timeline"
    static let showSelected = "Show selected line", showSelectedHelp = "Bring the selected subtitle into view without moving playback"
    static let follow = "Follow cursor"
    static let snap = "Snap", snapHelp = "Snap line boundaries to the cursor or sound onsets. Hold Shift to bypass."
    static let zoomHint = "Ctrl+scroll to zoom"
    static let usage = "Drag: all lines · Ctrl+drag: this line + later · Drag audio to seek"
    static let keysHint = "Shift bypass snap · Esc cancel"
    static let loading = "Loading audio waveform…"
    static func span(_ seconds: Double) -> String { String(format: "%.1f s", seconds) }
    static func delay(_ offset: Double) -> String { String(format: "Delay %+.2f s", offset) }
    static func rate(_ rate: Double) -> String? { abs(rate - 1) > 0.0001 ? String(format: "Rate %.4f×", rate) : nil }
    /// Keys the focused timeline handles itself, ahead of the window's shortcuts.
    static let timelineKeys: Set<String> = ["Left", "Right", "<Shift>Left", "<Shift>Right", "Escape"]

    /// Whether the timeline takes a window shortcut: the arrows while it has focus, and Escape only
    /// while a drag is under way, so Escape still leaves fullscreen otherwise, as on macOS.
    static func timelineClaims(_ trigger: String, focused: Bool, dragging: Bool) -> Bool {
        guard timelineKeys.contains(trigger) else { return false }
        return trigger == "Escape" ? dragging : focused
    }
}

/// The visual subtitle sync drawer below the video: the selected audio track's waveform with the subtitle
/// lines over it, for dragging lines onto the sound, as on macOS.
final class VisualSubtitleDrawer {
    /// The revealer that slides the drawer open below the video.
    let widget: Widget
    private let model: PlayerModel
    private let area: Widget
    private let accentProbe: Widget
    private let trackLabel: Widget
    private let undoButton: Widget
    private let earlierButton: Widget
    private let laterButton: Widget
    private let centerButton: Widget
    private let selectedButton: Widget
    private let followCheck: Widget
    private let snapCheck: Widget
    private let spanLabel: Widget
    private let statusLabel: Widget
    private let delayLabel: Widget
    private let rateLabel: Widget
    private let messageLabel: Widget
    private let loader = SubtitleWaveformLoader(scheduler: GLibScheduler.shared)
    private var state = VisualTimelineState()
    private var following = true
    private var snapping = true
    private struct CursorDrag { let session: UUID; let originalTime: Double; let grabOffset: Double }
    private var cursorDrag: CursorDrag?
    private var dragOrigin = (x: 0.0, y: 0.0)
    private var clock: SchedulerToken?
    private var destroyed = false
    private let font = pango_font_description_from_string("Sans 8")
    /// Snap targets for the drag under way: the sound onsets and the cursor when it began.
    private var dragTargets: [Double] = []

    /// Whether the timeline has keyboard focus or a drag is under way, so it gets its own keys.
    var ownsKeys: Bool { !destroyed && (gtk_widget_has_focus(area) != 0 || isDragging) }
    var isDragging: Bool { state.drag != nil || cursorDrag != nil }

    init(model: PlayerModel) {
        self.model = model
        let title = UI.label(VisualSyncText.title, classes: ["heading"])
        trackLabel = UI.label("", classes: ["caption", "dim-label"])
        gtk_label_set_ellipsize(cast(trackLabel), PANGO_ELLIPSIZE_END)
        undoButton = UI.textButton(VisualSyncText.undo, classes: ["flat"]) { [weak model] in model?.undoVisualSubtitleSync() }
        gtk_widget_set_tooltip_text(undoButton, VisualSyncText.undoHelp)
        let close = UI.iconButton("window-close-symbolic", tooltip: VisualSyncText.close + " (Ctrl+S)") { [weak model] in
            model?.showVisualSubtitleSync = false
        }
        UI.setAccessibleLabel(close, VisualSyncText.close)
        let header = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [title, UI.label("—", classes: ["dim-label"]), trackLabel,
                                                                     UI.spacer(), undoButton, close])

        earlierButton = UI.iconButton("go-previous-symbolic", tooltip: VisualSyncText.earlier) {}
        laterButton = UI.iconButton("go-next-symbolic", tooltip: VisualSyncText.later) {}
        centerButton = UI.textButton(VisualSyncText.center, classes: ["flat"]) {}
        gtk_widget_set_tooltip_text(centerButton, VisualSyncText.centerHelp)
        selectedButton = UI.textButton(VisualSyncText.showSelected, classes: ["flat"]) {}
        gtk_widget_set_tooltip_text(selectedButton, VisualSyncText.showSelectedHelp)
        followCheck = gtk_check_button_new_with_label(VisualSyncText.follow)
        gtk_check_button_set_active(cast(followCheck), 1)
        snapCheck = gtk_check_button_new_with_label(VisualSyncText.snap)
        gtk_check_button_set_active(cast(snapCheck), 1)
        gtk_widget_set_tooltip_text(snapCheck, VisualSyncText.snapHelp)
        spanLabel = UI.label("", classes: ["caption", "numeric"])
        let controls = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 6, [
            earlierButton, laterButton, centerButton, selectedButton, followCheck, snapCheck, UI.spacer(), spanLabel,
            UI.label(VisualSyncText.zoomHint, classes: ["caption", "dim-label"])
        ])

        area = gtk_drawing_area_new()
        gtk_drawing_area_set_content_height(cast(area), Int32(VisualTimelineState.height))
        gtk_widget_set_hexpand(area, 1)
        gtk_widget_set_focusable(area, 1)
        gtk_widget_set_can_focus(area, 1)
        UI.setAccessibleLabel(area, "Visual subtitle timing")
        messageLabel = UI.label("", classes: ["caption", "dim-label"])
        gtk_widget_set_halign(messageLabel, GTK_ALIGN_START); gtk_widget_set_valign(messageLabel, GTK_ALIGN_START)
        gtk_widget_set_margin_start(messageLabel, 8); gtk_widget_set_margin_top(messageLabel, 8)
        gtk_widget_set_can_target(messageLabel, 0)
        let surface = gtk_overlay_new()!
        gtk_overlay_set_child(cast(surface), area)
        gtk_overlay_add_overlay(cast(surface), messageLabel)
        gtk_widget_add_css_class(surface, "card")

        statusLabel = UI.label("", classes: ["caption", "dim-label"])
        gtk_label_set_ellipsize(cast(statusLabel), PANGO_ELLIPSIZE_END)
        gtk_widget_set_hexpand(statusLabel, 1); gtk_label_set_xalign(cast(statusLabel), 0)
        delayLabel = UI.label("", classes: ["caption", "accent", "numeric"])
        rateLabel = UI.label("", classes: ["caption", "numeric"])
        let footer = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [
            statusLabel, delayLabel, rateLabel, UI.label(VisualSyncText.keysHint, classes: ["caption", "dim-label"])
        ])
        // An invisible accent-coloured label lends the drawing the theme's accent colour.
        accentProbe = UI.label("", classes: ["accent"])
        gtk_widget_set_visible(accentProbe, 0)

        let drawer = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 8, [
            gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), header, controls, surface, footer, accentProbe
        ])
        for side in [gtk_widget_set_margin_bottom, gtk_widget_set_margin_start, gtk_widget_set_margin_end] { side(drawer, 12) }
        widget = gtk_revealer_new()
        gtk_revealer_set_transition_type(cast(widget), GTK_REVEALER_TRANSITION_TYPE_SLIDE_UP)
        gtk_revealer_set_child(cast(widget), drawer)

        setDrawFunc(area) { [weak self] context in self?.draw(context) }
        wireControls()
        wireInput()
        loader.onChange = { [weak self] in self?.showLoaderState() }
        onSignal(raw(widget), "destroy") { [weak self] in
            guard let self else { return }
            self.destroyed = true
            self.clock?.cancel()
            self.loader.cancel()
            pango_font_description_free(self.font)
        }
        bind()
    }

    // MARK: - Controls

    private func wireControls() {
        onSignal(raw(earlierButton), "clicked") { [weak self] in self?.pan(by: -(self?.state.span ?? 0) * 0.75) }
        onSignal(raw(laterButton), "clicked") { [weak self] in self?.pan(by: (self?.state.span ?? 0) * 0.75) }
        onSignal(raw(centerButton), "clicked") { [weak self] in
            guard let self else { return }
            self.setFollowing(true); self.center(on: self.model.playbackProgress.position)
        }
        onSignal(raw(selectedButton), "clicked") { [weak self] in
            guard let self, let cue = self.model.selectedCue else { return }
            self.setFollowing(false); self.center(on: self.model.sync.videoTime(for: cue.start))
        }
        onSignal(raw(followCheck), "toggled") { [weak self] in
            guard let self else { return }
            self.following = gtk_check_button_get_active(cast(self.followCheck)) != 0
            if self.following { self.center(on: self.model.playbackProgress.position) }
        }
        onSignal(raw(snapCheck), "toggled") { [weak self] in
            guard let self else { return }
            self.snapping = gtk_check_button_get_active(cast(self.snapCheck)) != 0
        }
    }

    private func setFollowing(_ on: Bool) {
        following = on
        if (gtk_check_button_get_active(cast(followCheck)) != 0) != on { gtk_check_button_set_active(cast(followCheck), on ? 1 : 0) }
    }

    private func center(on time: Double) {
        state.center(on: time, duration: model.duration)
        rangeChanged()
    }

    private func pan(by seconds: Double) {
        guard !isDragging else { return }
        setFollowing(false)
        state.pan(by: seconds, duration: model.duration)
        rangeChanged()
    }

    private func rangeChanged() {
        gtk_label_set_text(cast(spanLabel), VisualSyncText.span(state.span))
        gtk_widget_set_sensitive(earlierButton, state.start > 0 && !isDragging ? 1 : 0)
        gtk_widget_set_sensitive(laterButton, state.start + state.span < model.duration && !isDragging ? 1 : 0)
        loadWaveform()
        gtk_widget_queue_draw(area)
    }

    private func loadWaveform() {
        guard model.showVisualSubtitleSync, let media = model.media else { return }
        loader.load(media: media, track: model.audioTracks.first { $0.id == model.selectedAudioID },
                    start: state.start, span: state.span, audioDelay: model.audioDelay, mediaSession: model.mediaSession)
    }

    private func showLoaderState() {
        guard !destroyed else { return }
        let text = loader.loading && loader.waveform == nil ? VisualSyncText.loading : loader.message ?? ""
        gtk_label_set_text(cast(messageLabel), text)
        gtk_widget_set_visible(messageLabel, text.isEmpty ? 0 : 1)
        gtk_widget_queue_draw(area)
    }

    private func bind() {
        let bridge = ObservationBridge(scheduler: GLibScheduler.shared)
        bridge.bind({ [weak model] in model?.showVisualSubtitleSync ?? false }) { [weak self] show in
            guard let self, !self.destroyed else { return }
            gtk_revealer_set_reveal_child(cast(self.widget), show ? 1 : 0)
            if show {
                if self.following { self.center(on: self.model.playbackProgress.position) } else { self.loadWaveform() }
            } else {
                self.cancelDrag(); self.loader.cancel()
            }
        }
        bridge.bind({ [weak model] in (model?.mediaSession, model?.selectedAudioID ?? 0, model?.audioDelay ?? 0) }) { [weak self] _ in
            guard let self, !self.destroyed else { return }
            self.cancelDrag()
            self.setFollowing(true)
            self.center(on: self.model.playbackProgress.position)
        }
        bridge.bind({ [weak model] in
            (model?.audioTracks.first { $0.id == model?.selectedAudioID }?.title, model?.canUndoVisualSubtitleSync ?? false,
             model?.selectedCue != nil)
        }) { [weak self] title, canUndo, hasCue in
            guard let self, !self.destroyed else { return }
            gtk_label_set_text(cast(self.trackLabel), title ?? VisualSyncText.noAudio)
            gtk_widget_set_sensitive(self.undoButton, canUndo && !self.isDragging ? 1 : 0)
            gtk_widget_set_sensitive(self.selectedButton, hasCue && !self.isDragging ? 1 : 0)
        }
        bridge.bind({ [weak model] in
            (model?.cues ?? [], model?.sync ?? SubtitleSync(), model?.selectedCueID, model?.selectedSubtitleID ?? 0,
             model?.transcriptStatus ?? "")
        }) { [weak self] cues, sync, _, track, status in
            guard let self, !self.destroyed else { return }
            if self.state.drag != nil, !self.state.dragIsValid(session: self.model.mediaSession, track: track, sync: sync) {
                self.cancelDrag()
            }
            gtk_label_set_text(cast(self.statusLabel), cues.isEmpty ? status : VisualSyncText.usage)
            gtk_label_set_text(cast(self.delayLabel), VisualSyncText.delay(sync.offset))
            let rate = VisualSyncText.rate(sync.rate)
            gtk_label_set_text(cast(self.rateLabel), rate ?? "")
            gtk_widget_set_visible(self.rateLabel, rate == nil ? 0 : 1)
            gtk_widget_queue_draw(self.area)
        }
        clock = model.playbackProgress.changed.subscribe { [weak self] in self?.positionChanged() }
    }

    private func positionChanged() {
        guard !destroyed, model.showVisualSubtitleSync else { return }
        let position = model.playbackProgress.position
        if following, !isDragging, position < state.start || position > state.start + state.span * 0.9 { center(on: position) }
        gtk_widget_queue_draw(area)
    }

    // MARK: - Input

    private func wireInput() {
        let click = gtk_gesture_click_new()!
        onPress(raw(click)) { [weak self] count, x, y in
            guard let self, count == 2, self.cursorDrag == nil else { return }
            let width = Double(gtk_widget_get_width(self.area))
            self.state.width = width
            guard y >= VisualTimelineState.scrubHeight,
                  let block = self.state.blocks(self.model.cues, sync: self.model.sync).last(where: { $0.contains(x, y) }) else { return }
            self.state.drag = nil
            self.model.selectedCueID = block.cue.id
            self.model.seek(self.model.sync.videoTime(for: block.cue.start))
        }
        gtk_widget_add_controller(area, cast(click))

        let drag = gtk_gesture_drag_new()!
        onDragPoint(raw(drag), "drag-begin") { [weak self] x, y in
            guard let self else { return }
            let ctrl = gtk_event_controller_get_current_event_state(cast(drag)).rawValue & GDK_CONTROL_MASK.rawValue != 0
            self.beginDrag(x: x, y: y, following: ctrl)
        }
        onDragPoint(raw(drag), "drag-update") { [weak self] dx, dy in
            guard let self else { return }
            let shift = gtk_event_controller_get_current_event_state(cast(drag)).rawValue & GDK_SHIFT_MASK.rawValue != 0
            self.updateDrag(x: self.dragOrigin.x + dx, bypass: shift)
        }
        onDragPoint(raw(drag), "drag-end") { [weak self] dx, _ in
            guard let self else { return }
            self.endDrag(x: self.dragOrigin.x + dx)
        }
        // Losing the gesture to another widget must also release the playback scrub.
        onPointerSignal(raw(drag), "cancel") { [weak self] _ in self?.cancelDrag() }
        gtk_widget_add_controller(area, cast(drag))

        let scroll = gtk_event_controller_scroll_new(GtkEventControllerScrollFlags(rawValue:
            GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES.rawValue | GTK_EVENT_CONTROLLER_SCROLL_DISCRETE.rawValue))!
        let pointer = gtk_event_controller_motion_new()!
        var pointerX = 0.0
        onDragPoint(raw(pointer), "motion") { x, _ in pointerX = x }
        gtk_widget_add_controller(area, pointer)
        onScroll(raw(scroll)) { [weak self] dx, dy in
            guard let self, self.model.showVisualSubtitleSync, !self.isDragging else { return false }
            let ctrl = gtk_event_controller_get_current_event_state(cast(scroll)).rawValue & GDK_CONTROL_MASK.rawValue != 0
            self.setFollowing(false)
            self.state.width = Double(gtk_widget_get_width(self.area))
            self.state.scroll(dx: dx, dy: dy, zoom: ctrl, pointerX: pointerX, duration: self.model.duration)
            self.rangeChanged()
            return true
        }
        gtk_widget_add_controller(area, scroll)

        let keys = gtk_event_controller_key_new()!
        onKeyPressed(raw(keys)) { [weak self] key, state in self?.keyPressed(key, state) ?? false }
        gtk_widget_add_controller(area, keys)
    }

    private func beginDrag(x: Double, y: Double, following: Bool) {
        guard model.showVisualSubtitleSync else { return }
        gtk_widget_grab_focus(area)
        dragOrigin = (x, y)
        state.width = Double(gtk_widget_get_width(area))
        let position = model.playbackProgress.position
        let cursorX = state.x(position)
        let grabsCursor = position >= state.start && position <= state.start + state.span && abs(x - cursorX) <= 7
            && y >= 18 && y <= 160
        if (grabsCursor || y < VisualTimelineState.scrubHeight), model.loaded, model.duration > 0 {
            cursorDrag = CursorDrag(session: model.mediaSession, originalTime: position, grabOffset: grabsCursor ? x - cursorX : 0)
            model.setScrubbing(true)
            if !grabsCursor { scrub(at: x) }
        } else if let block = state.blocks(model.cues, sync: model.sync).last(where: { $0.contains(x, y) }) {
            model.selectedCueID = block.cue.id
            dragTargets = (loader.waveform?.onsets ?? []) + [position]
            state.beginDrag(at: x, cue: block.cue, sync: model.sync, session: model.mediaSession,
                            track: model.selectedSubtitleID, following: following)
        }
        rangeChanged()
    }

    private func updateDrag(x: Double, bypass: Bool) {
        if cursorDrag != nil { scrub(at: x); return }
        guard state.drag != nil else { return }
        guard state.dragIsValid(session: model.mediaSession, track: model.selectedSubtitleID, sync: model.sync) else {
            cancelDrag(); return
        }
        state.moveDrag(to: x, targets: dragTargets, snapping: snapping, bypass: bypass)
        gtk_widget_queue_draw(area)
    }

    private func endDrag(x: Double) {
        if cursorDrag != nil { scrub(at: x); finishCursorDrag(cancelled: false); return }
        guard state.drag != nil else { return }
        let value = state.endDrag(session: model.mediaSession, track: model.selectedSubtitleID, sync: model.sync)
        rangeChanged()
        if let value { model.applyVisualSubtitleSync(value) }
    }

    private func cancelDrag() {
        if cursorDrag != nil { finishCursorDrag(cancelled: true) }
        guard state.drag != nil else { return }
        state.drag = nil
        rangeChanged()
    }

    private func scrub(at x: Double) {
        guard let cursorDrag else { return }
        guard cursorDrag.session == model.mediaSession, model.isSeeking else { cancelDrag(); return }
        model.scrub(to: state.time(min(state.width, max(0, x - cursorDrag.grabOffset))))
        gtk_widget_queue_draw(area)
    }

    private func finishCursorDrag(cancelled: Bool) {
        guard let cursorDrag else { return }
        self.cursorDrag = nil
        if cursorDrag.session == model.mediaSession, model.isSeeking {
            if cancelled { model.scrub(to: cursorDrag.originalTime) }
            model.setScrubbing(false)
        }
        rangeChanged()
    }

    private func keyPressed(_ key: guint, _ modifiers: GdkModifierType) -> Bool {
        guard model.showVisualSubtitleSync else { return false }
        if key == guint(GDK_KEY_Escape) { let handled = isDragging; cancelDrag(); return handled }
        guard key == guint(GDK_KEY_Left) || key == guint(GDK_KEY_Right), let cue = model.selectedCue, !isDragging else { return false }
        let state = modifiers.rawValue
        model.applyVisualSubtitleSync(VisualTimelineState.nudged(model.sync, cue: cue, later: key == guint(GDK_KEY_Right),
            fine: state & GDK_SHIFT_MASK.rawValue != 0, followingOnly: state & GDK_CONTROL_MASK.rawValue != 0))
        return true
    }

    // MARK: - Drawing

    private func draw(_ context: OpaquePointer?) {
        guard let context, !destroyed else { return }
        state.width = Double(gtk_widget_get_width(area))
        var foreground = GdkRGBA(), accent = GdkRGBA()
        gtk_widget_get_color(area, &foreground)
        gtk_widget_get_color(accentProbe, &accent)
        func fill(_ color: GdkRGBA, _ alpha: Double, _ x: Double, _ y: Double, _ width: Double, _ height: Double) {
            cairo_set_source_rgba(context, Double(color.red), Double(color.green), Double(color.blue), alpha)
            cairo_rectangle(context, x, y, width, height)
            cairo_fill(context)
        }
        let span = state.span, start = state.start
        let tick = span <= 10 ? 1.0 : span <= 30 ? 5.0 : span <= 60 ? 10.0 : 20.0
        for time in stride(from: ceil(start / tick) * tick, through: start + span, by: tick) {
            let position = state.x(time)
            fill(foreground, 0.09, position, 21, 1, 138)
            text(context, clockTime(time), x: min(position + 4, state.width - 46), y: 4, color: foreground, alpha: 0.65)
        }
        if let waveform = loader.waveform, !waveform.peaks.isEmpty {
            cairo_set_source_rgba(context, Double(foreground.red), Double(foreground.green), Double(foreground.blue), 0.6)
            cairo_set_line_width(context, 1)
            for pixel in stride(from: 0, to: Int(state.width), by: 2) {
                let a = Int(floor((state.time(Double(pixel)) - waveform.start) / waveform.interval))
                let b = Int(ceil((state.time(Double(pixel + 2)) - waveform.start) / waveform.interval))
                let lo = max(0, a), hi = min(waveform.peaks.count, max(a + 1, b))
                guard lo < hi else { continue }
                // A fixed amplitude scale keeps cached sections from pulsing in height.
                let amplitude = max(0.5, Double(sqrt(waveform.peaks[lo..<hi].max() ?? 0)) * 26)
                cairo_move_to(context, Double(pixel) + 0.5, 56 - amplitude)
                cairo_line_to(context, Double(pixel) + 0.5, 56 + amplitude)
            }
            cairo_stroke(context)
        }
        let sync = state.displayedSync(model.sync)
        for block in state.blocks(model.cues, sync: sync) {
            let selected = block.cue.id == model.selectedCueID
            ThemeDrawing.roundedRect(context, block.x, block.y, block.width, VisualTimelineState.blockHeight, 4)
            cairo_set_source_rgba(context, Double(accent.red), Double(accent.green), Double(accent.blue),
                                  selected ? 0.85 : state.isAffected(block.cue) ? 0.5 : 0.28)
            cairo_fill(context)
            cairo_save(context)
            cairo_rectangle(context, block.x + 4, block.y, max(0, block.width - 8), VisualTimelineState.blockHeight)
            cairo_clip(context)
            text(context, block.cue.plainText.replacingOccurrences(of: "\n", with: " "), x: max(0, block.x) + 6, y: block.y + 3,
                 color: foreground, alpha: 1)
            cairo_restore(context)
        }
        if let snapped = state.drag?.snap { fill(accent, 1, state.x(snapped), 23, 1, 136) }
        let position = model.playbackProgress.position
        if position >= start, position <= start + span { fill(accent, 1, state.x(position), 21, 2, 138) }
        if let caption = state.dragCaption() { text(context, caption, x: 6, y: 160, color: accent, alpha: 1) }
        if gtk_widget_has_focus(area) != 0 {
            cairo_set_source_rgba(context, Double(accent.red), Double(accent.green), Double(accent.blue), 0.6)
            cairo_set_line_width(context, 1)
            ThemeDrawing.roundedRect(context, 1, 1, state.width - 2, VisualTimelineState.height - 2, 6)
            cairo_stroke(context)
        }
    }

    private func text(_ context: OpaquePointer, _ string: String, x: Double, y: Double, color: GdkRGBA, alpha: Double) {
        let layout = gtk_widget_create_pango_layout(area, string)
        defer { g_object_unref(gpointer(layout)) }
        pango_layout_set_font_description(layout, font)
        cairo_set_source_rgba(context, Double(color.red), Double(color.green), Double(color.blue), alpha)
        cairo_move_to(context, x, y)
        pango_cairo_show_layout(context, layout)
    }
}
