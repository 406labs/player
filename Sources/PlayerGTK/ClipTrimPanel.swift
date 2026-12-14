import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerPresentation

/// The clip panel's wording, as on macOS.
enum ClipExportText {
    static let title = "Trim clip"
    static let play = "Play selection", stop = "Stop preview"
    static let fit = "Fit selection", full = "Full video"
    static let zoomOut = "Zoom out", zoomIn = "Zoom in"
    static let scrollHint = "Scroll to pan · Ctrl+scroll to zoom"
    static let placeholder = "mm:ss.mmm"
    static let name = "Clip name"
    static let export = "Choose folder & export…"
    static let showFiles = "Show exported files"
    static let noSubtitles = "No subtitles"
    static let subtitlesHelp = "Subtitles are saved as a separate SRT, with saved timing corrections. ASS styling and image subtitles aren’t supported in SRT."
    static let formats = "MP4 · M4A · SRT"
    static let formatsHelp = "Each export gets a new folder. Audio uses its original timing; subtitle timing is adjusted to the clip."
    static let timeline = "Clip range timeline"
    static let timelineHelp = "Drag the start or end handle to trim. Drag the top of the selection to move it. Click the pictures to seek. Arrow keys adjust the last handle; Shift adjusts one second."
    static let invalidRange = "Enter valid start and end times, with the end after the start and within this file."
    static let hint = "Drag the handles to trim, the top of the selection to move it, or the pictures to scrub. − / + adjusts one frame."
    static let details = "Details", cancelShort = "Cancel"
    static let exported = "Clip exported"
    static let showInFiles = "Show in Files"
    static let dismiss = "Dismiss export status"

    static func close(running: Bool) -> String { running ? "Hide export progress" : "Close clip editor" }
    static func length(_ seconds: Double?) -> String { seconds.map { ClipSelection.timestamp($0) } ?? "" }
    static func edge(_ edge: ClipSelection.Edge) -> String { edge == .start ? "Start" : "End" }
    static func field(_ edge: ClipSelection.Edge) -> String { "Clip \(Self.edge(edge).lowercased())" }
    static func back(_ edge: ClipSelection.Edge) -> String { "Move \(Self.edge(edge).lowercased()) back one frame" }
    static func forward(_ edge: ClipSelection.Edge) -> String { "Move \(Self.edge(edge).lowercased()) forward one frame" }
    static func toPlayhead(_ edge: ClipSelection.Edge) -> String { "Set \(Self.edge(edge).lowercased()) to the playhead" }
    static func cancel(cancelling: Bool) -> String { cancelling ? "Cancelling…" : "Cancel export" }
    static func subtitle(_ title: String, available: Bool) -> String { title + (available ? "" : " · unavailable as SRT") }
    static func audio(_ title: String) -> String { "Audio: \(title)" }

    static func status(error: String?, validRange: Bool, outputs: Int) -> String {
        if let error { return error }
        if !validRange { return invalidRange }
        if outputs > 0 { return "Exported \(outputs) file(s)" }
        return hint
    }

    static func bar(running: Bool, cancelling: Bool, progress: Double, error: String?) -> String {
        if running { return cancelling ? "Cancelling export…" : "Exporting clip · \(Int(progress * 100))%" }
        return error ?? exported
    }
}

/// Track IDs are local to a file. Rebuild the menu when a reused ID gets a new label or format.
struct ClipSubtitleChoice: Equatable {
    let id: Int
    let label: String
    let available: Bool

    static func choices(_ tracks: [MediaTrack], canExport: (MediaTrack) -> Bool) -> [Self] {
        [Self(id: 0, label: ClipExportText.noSubtitles, available: true)] + tracks.map { track in
            let available = canExport(track)
            return Self(id: track.id, label: ClipExportText.subtitle(track.title, available: available), available: available)
        }
    }
}

/// Which keys the clip panel takes from the window's shortcuts, as on macOS.
enum ClipPanelKeys {
    static let timelineKeys: Set<String> = ["Left", "Right", "<Shift>Left", "<Shift>Right"]

    static func timelineClaims(_ trigger: String, focused: Bool) -> Bool { focused && timelineKeys.contains(trigger) }

    /// Escape closes an open panel unless a text field is being edited or a visual subtitle drag
    /// wants it to cancel; otherwise it keeps leaving fullscreen.
    static func escapeClosesPanel(open: Bool, editing: Bool, visualDragging: Bool, fromWindow: Bool) -> Bool {
        open && !editing && !visualDragging && fromWindow
    }
}

/// The macOS clip trim panel for the GTK player: a timeline of frames with start and end handles,
/// time fields, output options and export progress, below the video. A status bar keeps an export
/// visible after the panel closes.
final class ClipTrimPanel {
    let widget: Widget
    let bar: Widget
    private let model: PlayerModel
    private var exporter: ClipExportController { model.clipExporter }
    private let area: Widget
    private let pictures: [Widget]
    private let accentProbe: Widget
    private let lengthLabel: Widget
    private let playButton: Widget
    private let fitButton: Widget
    private let fullButton: Widget
    private let zoomOutButton: Widget
    private let zoomInButton: Widget
    private let closeButton: Widget
    private var edgeWidgets: [Widget] = []
    private var startEntry: Widget!
    private var endEntry: Widget!
    private let nameEntry: Widget
    private let modeDrop: Widget
    private let exportButton: Widget
    private let progressBar: Widget
    private let cancelButton: Widget
    private let showButton: Widget
    private let subtitleDrop: Widget
    private let audioLabel: Widget
    private let statusLabel: Widget
    private let barProgress: Widget
    private let barLabel: Widget
    private let barDetails: Widget
    private let barCancel: Widget
    private let barShow: Widget
    private let barDismiss: Widget
    private var state = ClipTimelineState(viewport: 0...1, width: 1)
    private var modes: [ClipExportMode] = []
    private var subtitleChoices: [ClipSubtitleChoice] = []
    private var settingText = false
    private var frameKey = ""
    private var frameTask: Task<Void, Never>?
    private var frameDelay: SchedulerToken?
    private var textures: [OpaquePointer?] = Array(repeating: nil, count: ClipTimelineState.frameCount)
    private var dragOrigin = (x: 0.0, y: 0.0)
    private var playheadX: Double?
    private var cursorMode: ClipTimelineState.Mode?
    private var clock: SchedulerToken?
    private var destroyed = false
    private let font = pango_font_description_from_string("Sans 8")

    var ownsKeys: Bool { !destroyed && model.showClipExport && (gtk_widget_has_focus(area) != 0 || state.drag != nil) }

    private var editable: Bool {
        !exporter.running && exporter.outputs.isEmpty && exporter.source?.media == model.media
    }

    init(model: PlayerModel) {
        self.model = model
        let title = UI.label(ClipExportText.title, classes: ["heading"])
        lengthLabel = UI.label("", classes: ["caption", "dim-label", "numeric"])
        playButton = UI.textButton(ClipExportText.play, classes: ["flat"]) { [weak model] in model?.previewClip() }
        fitButton = UI.textButton(ClipExportText.fit, classes: ["flat"]) { [weak model] in model?.clipExporter.fitSelection() }
        fullButton = UI.textButton(ClipExportText.full, classes: ["flat"]) { [weak model] in model?.clipExporter.showEntireVideo() }
        zoomOutButton = UI.iconButton("zoom-out-symbolic", tooltip: ClipExportText.zoomOut) { [weak model] in model?.clipExporter.zoom(2) }
        zoomInButton = UI.iconButton("zoom-in-symbolic", tooltip: ClipExportText.zoomIn) { [weak model] in model?.clipExporter.zoom(0.5) }
        UI.setAccessibleLabel(zoomOutButton, ClipExportText.zoomOut)
        UI.setAccessibleLabel(zoomInButton, ClipExportText.zoomIn)
        closeButton = UI.iconButton("window-close-symbolic", tooltip: ClipExportText.close(running: false)) { [weak model] in
            model?.showClipExport = false
        }
        let header = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [
            title, lengthLabel, UI.spacer(), playButton, fitButton, fullButton, zoomOutButton, zoomInButton, closeButton
        ])

        // Eight frames sit under a transparent drawing of the selection, handles and playhead.
        pictures = (0..<ClipTimelineState.frameCount).map { _ in
            let picture = gtk_picture_new()!
            gtk_picture_set_content_fit(cast(picture), GTK_CONTENT_FIT_COVER)
            gtk_widget_set_hexpand(picture, 1)
            gtk_widget_set_opacity(picture, 0.8)
            gtk_widget_set_size_request(picture, 1, 1)
            gtk_picture_set_can_shrink(cast(picture), 1)
            return picture
        }
        let strip = UI.box(GTK_ORIENTATION_HORIZONTAL, pictures)
        gtk_box_set_homogeneous(cast(strip), 1)
        gtk_widget_set_overflow(strip, GTK_OVERFLOW_HIDDEN)
        gtk_widget_set_margin_start(strip, Int32(ClipTimelineState.inset))
        gtk_widget_set_margin_end(strip, Int32(ClipTimelineState.inset))
        gtk_widget_set_margin_top(strip, Int32(ClipTimelineState.trackTop))
        gtk_widget_set_margin_bottom(strip, Int32(ClipTimelineState.height - ClipTimelineState.trackTop - ClipTimelineState.trackHeight))
        area = gtk_drawing_area_new()
        gtk_widget_set_hexpand(area, 1)
        gtk_widget_set_focusable(area, 1)
        gtk_widget_set_can_focus(area, 1)
        UI.setAccessibleLabel(area, ClipExportText.timeline)
        gtk_widget_set_tooltip_text(area, ClipExportText.timelineHelp)
        // A fixed-height base sizes the timeline; the frames fill the track inside it and the drawing
        // covers the whole area above them.
        let base = UI.box(GTK_ORIENTATION_HORIZONTAL)
        gtk_widget_set_size_request(base, -1, Int32(ClipTimelineState.height))
        gtk_widget_set_hexpand(base, 1)
        let timeline = gtk_overlay_new()!
        gtk_overlay_set_child(cast(timeline), base)
        gtk_overlay_add_overlay(cast(timeline), strip)
        gtk_overlay_add_overlay(cast(timeline), area)

        nameEntry = gtk_entry_new()
        gtk_entry_set_placeholder_text(cast(nameEntry), ClipExportText.name)
        UI.setAccessibleLabel(nameEntry, ClipExportText.name)
        gtk_widget_set_hexpand(nameEntry, 1)
        modeDrop = gtk_drop_down_new(nil, nil)
        exportButton = UI.textButton(ClipExportText.export, classes: ["suggested-action"]) { [weak model] in
            model?.stopClipPreview(); model?.clipExporter.chooseDestination()
        }
        progressBar = gtk_progress_bar_new()
        gtk_widget_set_size_request(progressBar, 100, -1)
        gtk_widget_set_valign(progressBar, GTK_ALIGN_CENTER)
        cancelButton = UI.textButton(ClipExportText.cancel(cancelling: false)) { [weak model] in model?.clipExporter.cancel() }
        showButton = UI.textButton(ClipExportText.showFiles) { [weak model] in model?.clipExporter.reveal() }
        let options = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 12, [nameEntry, modeDrop, progressBar, cancelButton, showButton, exportButton])

        subtitleDrop = gtk_drop_down_new(nil, nil)
        gtk_widget_set_tooltip_text(subtitleDrop, ClipExportText.subtitlesHelp)
        audioLabel = UI.label("", classes: ["caption", "dim-label"])
        gtk_label_set_ellipsize(cast(audioLabel), PANGO_ELLIPSIZE_END)
        let formats = UI.label(ClipExportText.formats, classes: ["caption", "dim-label"])
        gtk_widget_set_tooltip_text(formats, ClipExportText.formatsHelp)
        let tracks = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 12, [subtitleDrop, audioLabel, UI.spacer(), formats])

        statusLabel = UI.label("", classes: ["caption"])
        gtk_label_set_xalign(cast(statusLabel), 0)
        gtk_label_set_wrap(cast(statusLabel), 1)
        gtk_label_set_selectable(cast(statusLabel), 1)
        accentProbe = UI.label("", classes: ["accent"])
        gtk_widget_set_visible(accentProbe, 0)

        barProgress = gtk_progress_bar_new()
        gtk_widget_set_size_request(barProgress, 90, -1)
        gtk_widget_set_valign(barProgress, GTK_ALIGN_CENTER)
        barLabel = UI.label("")
        gtk_label_set_ellipsize(cast(barLabel), PANGO_ELLIPSIZE_END)
        barDetails = UI.textButton(ClipExportText.details, classes: ["flat"]) { [weak model] in model?.showClipExport = true }
        barCancel = UI.textButton(ClipExportText.cancelShort, classes: ["flat"]) { [weak model] in model?.clipExporter.cancel() }
        barShow = UI.textButton(ClipExportText.showInFiles, classes: ["flat"]) { [weak model] in model?.clipExporter.reveal() }
        barDismiss = UI.iconButton("window-close-symbolic", tooltip: ClipExportText.dismiss) { [weak model] in
            model?.clipExporter.clearResult()
        }
        UI.setAccessibleLabel(barDismiss, ClipExportText.dismiss)
        let barIcon = gtk_image_new_from_icon_name("edit-cut-symbolic")!
        bar = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 12, [barIcon, barProgress, barLabel, UI.spacer(), barDetails, barCancel, barShow, barDismiss])
        for side in [gtk_widget_set_margin_top, gtk_widget_set_margin_bottom, gtk_widget_set_margin_start, gtk_widget_set_margin_end] { side(bar, 8) }
        gtk_widget_set_visible(bar, 0)

        let edges = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 14)
        let panel = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 10, [
            gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), header, timeline, edges,
            gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), options, tracks, statusLabel, accentProbe
        ])
        for side in [gtk_widget_set_margin_bottom, gtk_widget_set_margin_start, gtk_widget_set_margin_end] { side(panel, 12) }
        widget = gtk_revealer_new()
        gtk_revealer_set_transition_type(cast(widget), GTK_REVEALER_TRANSITION_TYPE_SLIDE_UP)
        gtk_revealer_set_child(cast(widget), panel)

        startEntry = edgeControls(.start, into: edges)
        endEntry = edgeControls(.end, into: edges)
        UI.append(edges, UI.spacer())
        UI.append(edges, UI.label(ClipExportText.scrollHint, classes: ["caption", "dim-label"]))

        setDrawFunc(area) { [weak self] context in self?.draw(context) }
        wireOptions()
        wireInput()
        onSignal(raw(widget), "destroy") { [weak self] in
            guard let self else { return }
            self.destroyed = true
            self.clock?.cancel()
            self.clearFrames()
            pango_font_description_free(self.font)
        }
        bind()
    }

    private func edgeControls(_ edge: ClipSelection.Edge, into row: Widget) -> Widget {
        let entry = gtk_entry_new()!
        gtk_entry_set_placeholder_text(cast(entry), ClipExportText.placeholder)
        gtk_editable_set_width_chars(cast(entry), 10)
        gtk_widget_add_css_class(entry, "monospace")
        UI.setAccessibleLabel(entry, ClipExportText.field(edge))
        onSignal(raw(entry), "changed") { [weak self] in
            guard let self, !self.settingText else { return }
            let text = String(cString: gtk_editable_get_text(cast(entry)))
            if edge == .start { self.exporter.startText = text } else { self.exporter.endText = text }
            self.model.stopClipPreview()
        }
        onSignal(raw(entry), "activate") { [weak self] in
            guard let self, let time = PlaybackNavigation.time(String(cString: gtk_editable_get_text(cast(entry)))) else { return }
            self.model.adjustClipEdge(edge, to: time); self.exporter.fitSelection()
        }
        let back = UI.iconButton("list-remove-symbolic", tooltip: ClipExportText.back(edge)) { [weak self] in self?.adjust(edge, by: -1) }
        let forward = UI.iconButton("list-add-symbolic", tooltip: ClipExportText.forward(edge)) { [weak self] in self?.adjust(edge, by: 1) }
        let playhead = UI.iconButton("find-location-symbolic", tooltip: ClipExportText.toPlayhead(edge)) { [weak self] in
            guard let self else { return }
            self.model.adjustClipEdge(edge, to: self.model.position); self.exporter.fitSelection()
        }
        UI.setAccessibleLabel(back, ClipExportText.back(edge))
        UI.setAccessibleLabel(forward, ClipExportText.forward(edge))
        UI.setAccessibleLabel(playhead, ClipExportText.toPlayhead(edge))
        edgeWidgets += [entry, back, forward, playhead]
        UI.append(row, UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 5, [
            UI.label(ClipExportText.edge(edge), classes: ["caption", "dim-label"]), entry, back, forward, playhead
        ]))
        return entry
    }

    private func adjust(_ edge: ClipSelection.Edge, by frames: Double) {
        guard let selection = exporter.selection else { return }
        model.adjustClipEdge(edge, to: (edge == .start ? selection.start : selection.end) + frames * model.clipFrameStep)
    }

    private func wireOptions() {
        onSignal(raw(nameEntry), "changed") { [weak self] in
            guard let self, !self.settingText else { return }
            self.exporter.name = String(cString: gtk_editable_get_text(cast(self.nameEntry)))
        }
        onPointerSignal(raw(modeDrop), "notify::selected") { [weak self] _ in
            guard let self, !self.settingText else { return }
            let index = Int(gtk_drop_down_get_selected(cast(self.modeDrop)))
            if self.modes.indices.contains(index) { self.exporter.mode = self.modes[index] }
        }
        onPointerSignal(raw(subtitleDrop), "notify::selected") { [weak self] _ in
            guard let self, !self.settingText else { return }
            let index = Int(gtk_drop_down_get_selected(cast(self.subtitleDrop)))
            guard self.subtitleChoices.indices.contains(index) else { return }
            let choice = self.subtitleChoices[index]
            // A track that cannot become SRT stays unchosen, as the disabled macOS menu item does.
            if choice.available {
                self.exporter.subtitleID = choice.id
            } else {
                self.refresh()
            }
        }
    }

    private static func strings(_ items: [String]) -> OpaquePointer? {
        var pointers = items.map { UnsafePointer(strdup($0)) } + [nil]
        defer { pointers.forEach { free(UnsafeMutablePointer(mutating: $0)) } }
        return gtk_string_list_new(&pointers)
    }

    private func setDropDown(_ drop: Widget, items: [String], selected: Int) {
        let list = Self.strings(items)
        gtk_drop_down_set_model(cast(drop), list)
        g_object_unref(gpointer(list))
        gtk_drop_down_set_selected(cast(drop), guint(max(0, selected)))
    }

    private func bind() {
        let bridge = ObservationBridge(scheduler: GLibScheduler.shared)
        bridge.bind({ [weak model] in model?.showClipExport ?? false }) { [weak self] show in
            guard let self, !self.destroyed else { return }
            gtk_revealer_set_reveal_child(cast(self.widget), show ? 1 : 0)
            if !show { self.endDrag() }
            self.refresh()
        }
        bridge.bind({ [weak model] () -> String in
            guard let model else { return "" }
            let exporter = model.clipExporter
            return [exporter.startText, exporter.endText, exporter.name, exporter.mode.rawValue, "\(exporter.subtitleID)",
                    "\(exporter.subtitleTracks.map(\.id))", exporter.audioTitle, "\(exporter.running)", "\(exporter.cancelling)",
                    "\(exporter.progress)", exporter.error ?? "", "\(exporter.outputs.count)", "\(exporter.viewport)",
                    exporter.source?.media.path ?? "", model.media?.path ?? "", "\(model.isPreviewingClip)"].joined(separator: "\u{1f}")
        }) { [weak self] _ in self?.refresh() }
        clock = model.playbackProgress.changed.subscribe { [weak self] in
            guard let self, !self.destroyed, self.model.showClipExport else { return }
            let x = self.state.viewport.contains(self.model.playbackProgress.position)
                ? self.state.x(self.model.playbackProgress.position).rounded() : nil
            guard x != self.playheadX else { return }
            self.playheadX = x
            gtk_widget_queue_draw(self.area)
        }
    }

    private func refresh() {
        guard !destroyed else { return }
        let editable = editable, running = exporter.running, done = !exporter.outputs.isEmpty
        settingText = true
        defer { settingText = false }
        gtk_label_set_text(cast(lengthLabel), ClipExportText.length(exporter.rangeDuration))
        gtk_button_set_label(cast(playButton), model.isPreviewingClip ? ClipExportText.stop : ClipExportText.play)
        gtk_widget_set_sensitive(playButton, editable && exporter.selection != nil ? 1 : 0)
        for button in [fitButton, fullButton, zoomOutButton, zoomInButton] { gtk_widget_set_sensitive(button, editable ? 1 : 0) }
        gtk_widget_set_tooltip_text(closeButton, ClipExportText.close(running: running))
        UI.setAccessibleLabel(closeButton, ClipExportText.close(running: running))
        for widget in edgeWidgets { gtk_widget_set_sensitive(widget, editable ? 1 : 0) }
        setText(startEntry, exporter.startText)
        setText(endEntry, exporter.endText)
        setText(nameEntry, exporter.name)
        gtk_widget_set_sensitive(nameEntry, editable ? 1 : 0)

        let sourceModes = exporter.source?.modes ?? []
        if sourceModes != modes {
            modes = sourceModes
            setDropDown(modeDrop, items: modes.map(\.title), selected: modes.firstIndex(of: exporter.mode) ?? 0)
        } else if let index = modes.firstIndex(of: exporter.mode), gtk_drop_down_get_selected(cast(modeDrop)) != guint(index) {
            gtk_drop_down_set_selected(cast(modeDrop), guint(index))
        }
        gtk_widget_set_visible(modeDrop, modes.isEmpty ? 0 : 1)
        gtk_widget_set_sensitive(modeDrop, editable ? 1 : 0)

        let tracks = exporter.subtitleTracks
        let choices = ClipSubtitleChoice.choices(tracks, canExport: exporter.canExportSubtitle)
        let selected = choices.firstIndex { $0.id == exporter.subtitleID } ?? 0
        if choices != subtitleChoices {
            subtitleChoices = choices
            setDropDown(subtitleDrop, items: choices.map(\.label), selected: selected)
        } else if gtk_drop_down_get_selected(cast(subtitleDrop)) != guint(selected) {
            gtk_drop_down_set_selected(cast(subtitleDrop), guint(selected))
        }
        gtk_widget_set_sensitive(subtitleDrop, editable && !tracks.isEmpty ? 1 : 0)
        gtk_label_set_text(cast(audioLabel), ClipExportText.audio(exporter.audioTitle))
        gtk_widget_set_visible(audioLabel, exporter.mode.includesAudio ? 1 : 0)

        gtk_widget_set_visible(progressBar, running ? 1 : 0)
        gtk_progress_bar_set_fraction(cast(progressBar), exporter.progress)
        gtk_widget_set_visible(cancelButton, running ? 1 : 0)
        gtk_button_set_label(cast(cancelButton), ClipExportText.cancel(cancelling: exporter.cancelling))
        gtk_widget_set_sensitive(cancelButton, exporter.cancelling ? 0 : 1)
        gtk_widget_set_visible(showButton, !running && done ? 1 : 0)
        gtk_widget_set_visible(exportButton, !running && !done ? 1 : 0)
        gtk_widget_set_sensitive(exportButton, editable && exporter.selection != nil ? 1 : 0)

        gtk_label_set_text(cast(statusLabel), ClipExportText.status(error: exporter.error, validRange: exporter.selection != nil,
                                                                     outputs: exporter.outputs.count))
        let problem = exporter.error != nil || exporter.selection == nil
        gtk_widget_remove_css_class(statusLabel, problem ? "dim-label" : "error")
        gtk_widget_add_css_class(statusLabel, problem ? "error" : "dim-label")

        let showBar = !model.showClipExport && (running || done || exporter.error != nil)
        gtk_widget_set_visible(bar, showBar ? 1 : 0)
        gtk_label_set_text(cast(barLabel), ClipExportText.bar(running: running, cancelling: exporter.cancelling,
                                                               progress: exporter.progress, error: exporter.error))
        gtk_widget_set_visible(barProgress, running ? 1 : 0)
        gtk_progress_bar_set_fraction(cast(barProgress), exporter.progress)
        gtk_widget_set_visible(barDetails, running ? 1 : 0)
        gtk_widget_set_visible(barCancel, running ? 1 : 0)
        gtk_widget_set_sensitive(barCancel, exporter.cancelling ? 0 : 1)
        gtk_widget_set_visible(barShow, !running && done ? 1 : 0)
        gtk_widget_set_visible(barDismiss, running ? 0 : 1)

        state.viewport = exporter.viewport
        loadFrames()
        gtk_widget_queue_draw(area)
    }

    private func setText(_ entry: Widget, _ text: String) {
        guard gtk_widget_get_focus_child(entry) == nil else { return }
        if String(cString: gtk_editable_get_text(cast(entry))) != text { gtk_editable_set_text(cast(entry), text) }
    }

    private func loadFrames() {
        let media = model.showClipExport && exporter.source?.videoStream != nil ? exporter.source?.media : nil
        let viewport = exporter.viewport
        let key = "\(media?.path ?? ""):\(viewport.lowerBound):\(viewport.upperBound)"
        guard key != frameKey else { return }
        frameKey = key
        clearFrames()
        guard let media else { return }
        let times = ClipTimelineState(viewport: viewport, width: 1).frameTimes
        frameDelay = GLibScheduler.shared.schedule(after: 0.18) { [weak self] in
            guard let self, self.frameKey == key else { return }
            self.frameTask = Task.detached(priority: .utility) { [weak self] in
                for (index, time) in times.enumerated() {
                    guard !Task.isCancelled else { return }
                    let data = await HistoryStill.timeline.frame(media: media, time: time)
                    GLibScheduler.shared.perform { [weak self] in
                        guard let self, !self.destroyed, self.frameKey == key, let data, let texture = UI.texture(data) else { return }
                        if let old = self.textures[index] { g_object_unref(gpointer(old)) }
                        self.textures[index] = texture
                        gtk_picture_set_paintable(cast(self.pictures[index]), texture)
                    }
                }
            }
        }
    }

    private func clearFrames() {
        frameDelay?.cancel(); frameDelay = nil
        frameTask?.cancel(); frameTask = nil
        for (index, texture) in textures.enumerated() {
            gtk_picture_set_paintable(cast(pictures[index]), nil)
            if let texture { g_object_unref(gpointer(texture)) }
            textures[index] = nil
        }
    }

    private func wireInput() {
        let drag = gtk_gesture_drag_new()!
        onDragPoint(raw(drag), "drag-begin") { [weak self] x, y in self?.beginDrag(x: x, y: y) }
        onDragPoint(raw(drag), "drag-update") { [weak self] dx, _ in
            guard let self else { return }
            self.updateDrag(x: self.dragOrigin.x + dx)
        }
        onDragPoint(raw(drag), "drag-end") { [weak self] dx, _ in
            guard let self else { return }
            self.updateDrag(x: self.dragOrigin.x + dx)
            self.endDrag()
        }
        // A gesture GTK cancels, such as when another widget takes the grab, sends no drag-end.
        onPointerSignal(raw(drag), "cancel") { [weak self] _ in self?.endDrag() }
        gtk_widget_add_controller(area, cast(drag))

        let pointer = gtk_event_controller_motion_new()!
        var pointerX = 0.0
        onDragPoint(raw(pointer), "motion") { [weak self] x, y in
            pointerX = x
            self?.updateCursor(x: x, y: y)
        }
        gtk_widget_add_controller(area, pointer)

        let scroll = gtk_event_controller_scroll_new(GtkEventControllerScrollFlags(rawValue:
            GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES.rawValue | GTK_EVENT_CONTROLLER_SCROLL_DISCRETE.rawValue))!
        onScroll(raw(scroll)) { [weak self] dx, dy in
            guard let self, self.model.showClipExport, self.editable, self.state.drag == nil else { return false }
            let ctrl = gtk_event_controller_get_current_event_state(cast(scroll)).rawValue & GDK_CONTROL_MASK.rawValue != 0
            self.state.width = Double(gtk_widget_get_width(self.area))
            switch self.state.scroll(dx: dx, dy: dy, zoom: ctrl, pointerX: pointerX) {
            case .pan(let seconds): self.exporter.pan(by: seconds)
            case .zoom(let delta, let anchor): self.exporter.zoom(delta: delta, anchor: anchor)
            }
            return true
        }
        gtk_widget_add_controller(area, scroll)

        let keys = gtk_event_controller_key_new()!
        onKeyPressed(raw(keys)) { [weak self] key, state in self?.keyPressed(key, state) ?? false }
        gtk_widget_add_controller(area, keys)
    }

    /// Pauses for trimming, as on macOS: no preview, playback stopped, seeks while dragging.
    private func beginTracking() {
        model.stopClipPreview()
        model.engine.set("pause", "yes"); model.paused = true
        model.setScrubbing(true)
    }

    private func endTracking() {
        if model.isSeeking { model.setScrubbing(false) }
    }

    private func beginDrag(x: Double, y: Double) {
        guard model.showClipExport, editable, let selection = exporter.selection else { return }
        gtk_widget_grab_focus(area)
        dragOrigin = (x, y)
        state.width = Double(gtk_widget_get_width(area))
        let mode = state.hit(x: x, y: y, selection: selection)
        state.beginDrag(mode, at: x, selection: selection, session: model.mediaSession)
        beginTracking()
        if mode == .scrub { model.scrub(to: state.time(x)) }
        gtk_widget_queue_draw(area)
    }

    private func updateDrag(x: Double) {
        guard let drag = state.drag else { return }
        guard state.dragIsValid(session: model.mediaSession), model.isSeeking else { endDrag(); return }
        if drag.mode == .scrub { model.scrub(to: state.time(x)); return }
        guard let next = state.dragged(to: x, step: model.clipFrameStep) else { return }
        exporter.setSelection(next.selection)
        model.scrub(to: next.preview)
    }

    /// Ends a drag, whether released or cut short by closing the panel or changing files.
    private func endDrag() {
        guard state.drag != nil else { return }
        state.endDrag()
        endTracking()
        gtk_widget_queue_draw(area)
    }

    private func keyPressed(_ key: guint, _ modifiers: GdkModifierType) -> Bool {
        guard model.showClipExport, editable, state.drag == nil,
              key == guint(GDK_KEY_Left) || key == guint(GDK_KEY_Right), let selection = exporter.selection,
              let next = state.nudged(selection, later: key == guint(GDK_KEY_Right),
                                      coarse: modifiers.rawValue & GDK_SHIFT_MASK.rawValue != 0, step: model.clipFrameStep)
        else { return false }
        beginTracking()
        exporter.setSelection(next.selection)
        model.scrub(to: next.preview)
        endTracking()
        return true
    }

    private func updateCursor(x: Double, y: Double) {
        var mode = ClipTimelineState.Mode.scrub
        if editable, state.drag == nil, let selection = exporter.selection,
           y >= ClipTimelineState.trackTop - 5, y <= ClipTimelineState.trackTop + ClipTimelineState.trackHeight + 5 {
            state.width = Double(gtk_widget_get_width(area))
            mode = state.hit(x: x, y: y, selection: selection)
        }
        guard mode != cursorMode else { return }
        cursorMode = mode
        switch mode {
        case .start, .end: gtk_widget_set_cursor_from_name(area, "ew-resize")
        case .move: gtk_widget_set_cursor_from_name(area, "grab")
        case .scrub: gtk_widget_set_cursor_from_name(area, nil)
        }
    }

    private func draw(_ context: OpaquePointer?) {
        guard let context, !destroyed else { return }
        state.width = Double(gtk_widget_get_width(area))
        state.viewport = exporter.viewport
        var foreground = GdkRGBA(), accent = GdkRGBA()
        gtk_widget_get_color(area, &foreground)
        gtk_widget_get_color(accentProbe, &accent)
        func source(_ color: GdkRGBA, _ alpha: Double) {
            cairo_set_source_rgba(context, Double(color.red), Double(color.green), Double(color.blue), alpha)
        }
        let top = ClipTimelineState.trackTop, height = ClipTimelineState.trackHeight
        let left = ClipTimelineState.inset, right = state.width - ClipTimelineState.inset
        if textures.allSatisfy({ $0 == nil }) {
            cairo_set_source_rgba(context, 0, 0, 0, 0.35)
            ThemeDrawing.roundedRect(context, left, top, right - left, height, 4)
            cairo_fill(context)
        }
        let selection = exporter.selection
        let edges = selection.map { (a: max(left, min(right, state.x($0.start))), b: max(left, min(right, state.x($0.end)))) }
        if let (a, b) = edges {
            cairo_set_source_rgba(context, 0, 0, 0, 0.65)
            cairo_rectangle(context, left, top, a - left, height)
            cairo_rectangle(context, b, top, right - b, height)
            cairo_fill(context)
        }
        for index in 0...4 {
            let value = state.viewport.lowerBound + Double(index) / 4 * (state.viewport.upperBound - state.viewport.lowerBound)
            let label = clockTime(value)
            text(context, label, x: min(state.width - 40, max(0, state.x(value) - 16)), y: 2, color: foreground, alpha: 0.65)
        }
        if let selection, let (a, b) = edges {
            source(accent, 1)
            cairo_set_line_width(context, 2)
            cairo_rectangle(context, a, top - 2, b - a, height + 4)
            cairo_stroke(context)
            cairo_rectangle(context, a, top - 4, b - a, 5)
            cairo_fill(context)
            for time in [selection.start, selection.end] where state.viewport.contains(time) {
                let x = state.x(time)
                source(accent, 1)
                ThemeDrawing.roundedRect(context, x - 6, top - 4, 12, height + 8, 3)
                cairo_fill(context)
                cairo_set_source_rgba(context, 0, 0, 0, 0.65)
                cairo_rectangle(context, x - 1, top + height / 2 - 8, 2, 16)
                cairo_fill(context)
            }
        }
        let position = model.playbackProgress.position
        if state.viewport.contains(position) {
            cairo_set_source_rgba(context, 1, 1, 1, 1)
            cairo_set_line_width(context, 1.5)
            cairo_move_to(context, state.x(position), top - 7)
            cairo_line_to(context, state.x(position), top + height + 7)
            cairo_stroke(context)
        }
        if gtk_widget_has_focus(area) != 0 {
            source(accent, 0.6)
            cairo_set_line_width(context, 1)
            ThemeDrawing.roundedRect(context, 1, 1, state.width - 2, ClipTimelineState.height - 2, 6)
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
