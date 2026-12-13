import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerPresentation

/// The subtitle timing panel's wording, the same as the macOS panel's.
enum SubtitleTimingText {
    static let title = "Subtitle timing"
    static let close = "Close subtitle panel"
    static let hint = "Pause on a spoken line, then match it below."
    static let searchPlaceholder = "Search words in any order"
    static let searchHelp = "Matches all words in any order. Punctuation, accents, and capitalization are ignored."
    static let noMatches = "No matching lines."
    static let now = "Now"
    static let follow = "Follow playback", following = "Following"
    static let followHelp = "Keep the current subtitle in view. Scrolling or selecting a line pauses following."
    static let followDisabledHelp = "Clear search to follow playback"
    static let jump = "Jump to this subtitle"
    static let matchSecond = "Match second point to fix drift"
    static let delayHeading = "Subtitle delay"
    static let earlier = "−0.1s", later = "+0.1s"
    static let earlierHelp = "Show earlier · [", laterHelp = "Show later · ]"
    static let reset = "Reset"
    static let resetAudio = "Reset audio timing"
    static let exportSRT = "Synced SRT…", exportStyled = "Synced ASS/SSA (preserve styling)…"

    static func track(_ title: String?) -> String { title ?? "Subtitles off" }
    static let menuItem = "Subtitle Timing\u{2026}"
    static func visualTimeline(open: Bool) -> String { open ? "Hide visual timeline" : "Open visual timeline" }
    static func match(_ position: Double) -> String { "Match to \(clockTime(position))" }
    /// The subtitle offset, noting a drift correction when one is applied.
    static func delay(_ sync: SubtitleSync) -> String {
        let offset = String(format: "%+.2f s", sync.offset)
        return sync.rate == 1 ? offset : offset + ", drift corrected"
    }
    static func audioTiming(_ delay: Double) -> String { String(format: "Audio timing: %+.2f s", delay) }
    static func export(busy: Bool) -> String { busy ? "Exporting…" : "Export synced subtitles…" }
}

/// The subtitle timing panel beside the video: the selected track's lines with the current one marked,
/// search, matching a line to the paused time, drift, timing nudges and resets, and synced export.
/// It wraps the player's content in a split view on the right, as the episode sidebar does on the left.
final class SubtitleTimingPanel {
    /// The split view holding the panel and `content`.
    let widget: Widget
    private let model: PlayerModel
    private let trackLabel: Widget
    private let visualButton: Widget
    private let search: Widget
    private let list: Widget
    private let placeholder: Widget
    private let scroller: Widget
    private let followButton: Widget
    private let matchButton: Widget
    private let driftButton: Widget
    private let delayLabel: Widget
    private let nudgeBox: Widget
    private let resetButton: Widget
    private let audioLabel: Widget
    private let resetAudioButton: Widget
    private let exportButton: Widget
    private var rows: [(id: Int, row: Widget, time: Widget, now: Widget)] = []
    private var following = true
    private var applyingSelection = false
    private var scrollRequest: SchedulerToken?
    private var clock: SchedulerToken?
    private var destroyed = false
    private var matchLabel = ""

    init(model: PlayerModel, content: Widget) {
        self.model = model
        let title = UI.label(SubtitleTimingText.title, classes: ["heading"])
        gtk_widget_set_hexpand(title, 1); gtk_label_set_xalign(cast(title), 0)
        let close = UI.iconButton("window-close-symbolic", tooltip: SubtitleTimingText.close + " (Ctrl+Alt+S)") { [weak model] in
            model?.showSubtitles = false
        }
        UI.setAccessibleLabel(close, SubtitleTimingText.close)
        let header = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 4, [title, close])

        let hint = UI.label(SubtitleTimingText.hint, classes: ["dim-label"])
        gtk_label_set_wrap(cast(hint), 1); gtk_label_set_xalign(cast(hint), 0)
        visualButton = gtk_toggle_button_new_with_label(SubtitleTimingText.visualTimeline(open: false))
        gtk_widget_set_halign(visualButton, GTK_ALIGN_START)

        trackLabel = UI.label("", classes: ["caption", "dim-label"])
        gtk_label_set_xalign(cast(trackLabel), 0)
        gtk_label_set_ellipsize(cast(trackLabel), PANGO_ELLIPSIZE_END)

        var searched: (String) -> Void = { _ in }
        search = UI.searchEntry(placeholder: SubtitleTimingText.searchPlaceholder) { searched($0) }
        gtk_widget_set_tooltip_text(search, SubtitleTimingText.searchHelp)
        UI.setAccessibleLabel(search, "Find a subtitle line")

        list = gtk_list_box_new()
        gtk_widget_add_css_class(list, "boxed-list")
        gtk_list_box_set_selection_mode(cast(list), GTK_SELECTION_SINGLE)
        placeholder = UI.label("", classes: ["dim-label"])
        gtk_label_set_wrap(cast(placeholder), 1)
        gtk_widget_set_margin_top(placeholder, 20); gtk_widget_set_margin_bottom(placeholder, 20)
        gtk_widget_set_margin_start(placeholder, 12); gtk_widget_set_margin_end(placeholder, 12)
        gtk_list_box_set_placeholder(cast(list), placeholder)
        scroller = UI.scrolledList(list)

        followButton = gtk_toggle_button_new_with_label(SubtitleTimingText.follow)
        gtk_widget_add_css_class(followButton, "flat")
        gtk_widget_set_halign(followButton, GTK_ALIGN_START)

        matchButton = UI.textButton(SubtitleTimingText.match(0), classes: ["suggested-action"]) { [weak model] in
            model?.matchSelected()
        }
        driftButton = UI.textButton(SubtitleTimingText.matchSecond) { [weak model] in model?.matchSelected(secondPoint: true) }

        let delayHeading = UI.label(SubtitleTimingText.delayHeading, classes: ["caption-heading"])
        gtk_label_set_xalign(cast(delayHeading), 0)
        delayLabel = UI.label("", classes: ["accent", "numeric"])
        gtk_label_set_xalign(cast(delayLabel), 0)
        let delayText = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 2, [delayHeading, delayLabel])
        gtk_widget_set_hexpand(delayText, 1)
        let earlier = UI.textButton(SubtitleTimingText.earlier) { [weak model] in model?.nudge(-0.1) }
        gtk_widget_set_tooltip_text(earlier, SubtitleTimingText.earlierHelp)
        let later = UI.textButton(SubtitleTimingText.later) { [weak model] in model?.nudge(0.1) }
        gtk_widget_set_tooltip_text(later, SubtitleTimingText.laterHelp)
        nudgeBox = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 6, [delayText, earlier, later])

        resetButton = UI.textButton(SubtitleTimingText.reset) { [weak model] in model?.resetSync() }
        exportButton = gtk_menu_button_new()
        let exportRow = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 6, [resetButton, UI.spacer(), exportButton])

        audioLabel = UI.label("", classes: ["caption", "numeric"])
        gtk_label_set_xalign(cast(audioLabel), 0); gtk_widget_set_hexpand(audioLabel, 1)
        resetAudioButton = UI.textButton(SubtitleTimingText.resetAudio, classes: ["flat"]) { [weak model] in model?.resetAudioSync() }
        let audioRow = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 6, [audioLabel, resetAudioButton])

        let controls = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 10, [matchButton, driftButton, nudgeBox, exportRow, audioRow])
        let panel = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 8, [
            header, hint, visualButton, trackLabel, search, scroller, followButton, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), controls
        ])
        gtk_widget_set_vexpand(scroller, 1)
        for side in [gtk_widget_set_margin_top, gtk_widget_set_margin_bottom, gtk_widget_set_margin_start, gtk_widget_set_margin_end] {
            side(panel, 12)
        }

        widget = adw_overlay_split_view_new()
        adw_overlay_split_view_set_sidebar_position(cast(widget), GTK_PACK_END)
        adw_overlay_split_view_set_collapsed(cast(widget), 0)
        adw_overlay_split_view_set_min_sidebar_width(cast(widget), 321)
        adw_overlay_split_view_set_max_sidebar_width(cast(widget), 321)
        adw_overlay_split_view_set_sidebar(cast(widget), panel)
        adw_overlay_split_view_set_content(cast(widget), content)
        adw_overlay_split_view_set_show_sidebar(cast(widget), 0)

        searched = { [weak model] text in model?.search = text }
        onSignal(raw(visualButton), "toggled") { [weak self] in
            guard let self else { return }
            let on = gtk_toggle_button_get_active(cast(self.visualButton)) != 0
            if self.model.showVisualSubtitleSync != on { self.model.showVisualSubtitleSync = on }
        }
        onSignal(raw(followButton), "toggled") { [weak self] in
            guard let self else { return }
            self.following = gtk_toggle_button_get_active(cast(self.followButton)) != 0
            self.showFollowing()
            if self.following { self.scrollToCurrent() }
        }
        onPointerSignal(raw(list), "row-selected") { [weak self] row in
            guard let self, !self.applyingSelection, let row else { return }
            let index = Int(gtk_list_box_row_get_index(cast(row)))
            guard self.rows.indices.contains(index) else { return }
            self.setFollowing(false)
            self.model.selectedCueID = self.rows[index].id
        }
        let scroll = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL)
        onScroll(raw(scroll)) { [weak self] _, _ in self?.setFollowing(false); return false }
        gtk_widget_add_controller(scroller, scroll)
        onSignal(raw(widget), "destroy") { [weak self] in
            self?.destroyed = true
            self?.scrollRequest?.cancel()
            self?.clock?.cancel()
        }
        bind()
    }

    private func bind() {
        let bridge = ObservationBridge(scheduler: GLibScheduler.shared)
        bridge.bind({ [weak model] in model?.showSubtitles ?? false }) { [weak self] show in
            guard let self, !self.destroyed else { return }
            adw_overlay_split_view_set_show_sidebar(cast(self.widget), show ? 1 : 0)
            if show { self.showMatchTime(); self.scrollToCurrent() }
        }
        bridge.bind({ [weak model] in model?.showVisualSubtitleSync ?? false }) { [weak self] open in
            guard let self, !self.destroyed else { return }
            gtk_button_set_label(cast(self.visualButton), SubtitleTimingText.visualTimeline(open: open))
            if (gtk_toggle_button_get_active(cast(self.visualButton)) != 0) != open {
                gtk_toggle_button_set_active(cast(self.visualButton), open ? 1 : 0)
            }
        }
        bridge.bind({ [weak model] in model?.transcriptRows ?? [] }) { [weak self] rows in
            self?.rebuild(rows)
        }
        bridge.bind({ [weak model] in (model?.activeCueIDs ?? [], model?.currentCueID) }) { [weak self] active, _ in
            guard let self, !self.destroyed else { return }
            for row in self.rows {
                let on = active.contains(row.id)
                gtk_widget_set_visible(row.now, on ? 1 : 0)
                if on { gtk_widget_add_css_class(row.time, "accent") } else { gtk_widget_remove_css_class(row.time, "accent") }
            }
            self.scrollToCurrent()
        }
        bridge.bind({ [weak model] in model?.selectedCueID }) { [weak self] id in self?.select(id) }
        bridge.bind({ [weak model] in
            (model?.cues.isEmpty ?? true, model?.transcriptStatus ?? "", model?.search ?? "")
        }) { [weak self] empty, status, search in
            guard let self, !self.destroyed else { return }
            gtk_label_set_text(cast(self.placeholder), empty ? status : SubtitleTimingText.noMatches)
            if gtk_editable_get_text(cast(self.search)).map({ String(cString: $0) }) != search {
                gtk_editable_set_text(cast(self.search), search)
            }
            self.showFollowing()
        }
        bridge.bind({ [weak model] in
            (model?.selectedTrack?.title, model?.selectedCue != nil, model?.hasFirstAnchor ?? false, model?.sync ?? SubtitleSync())
        }) { [weak self] title, hasCue, anchored, sync in
            guard let self, !self.destroyed else { return }
            gtk_label_set_text(cast(self.trackLabel), SubtitleTimingText.track(title))
            gtk_widget_set_sensitive(self.matchButton, hasCue ? 1 : 0)
            gtk_widget_set_visible(self.driftButton, anchored ? 1 : 0)
            gtk_widget_set_sensitive(self.driftButton, hasCue ? 1 : 0)
            gtk_label_set_text(cast(self.delayLabel), SubtitleTimingText.delay(sync))
            let hasTrack = title != nil
            gtk_widget_set_sensitive(self.nudgeBox, hasTrack ? 1 : 0)
            gtk_widget_set_sensitive(self.resetButton, hasTrack ? 1 : 0)
        }
        bridge.bind({ [weak model] in
            (model?.cues.isEmpty ?? true, model?.canExportStyledSubtitles ?? false, model?.exportingSubtitles ?? false,
             model?.selectedTrack != nil)
        }) { [weak self] noCues, styled, busy, hasTrack in
            self?.rebuildExport(noCues: noCues, styled: styled, busy: busy, hasTrack: hasTrack)
        }
        bridge.bind({ [weak model] in model?.audioDelay ?? 0 }) { [weak self] delay in
            guard let self, !self.destroyed else { return }
            gtk_label_set_text(cast(self.audioLabel), SubtitleTimingText.audioTiming(delay))
            gtk_widget_set_sensitive(self.resetAudioButton, delay == 0 ? 0 : 1)
        }
        clock = model.playbackProgress.changed.subscribe { [weak self] in self?.showMatchTime() }
        showMatchTime()
    }

    private func showMatchTime() {
        guard !destroyed, model.showSubtitles else { return }
        let label = SubtitleTimingText.match(model.playbackProgress.position)
        guard label != matchLabel else { return }
        matchLabel = label
        gtk_button_set_label(cast(matchButton), label)
    }

    private func rebuild(_ transcript: [SubtitleTranscriptRow]) {
        guard !destroyed else { return }
        applyingSelection = true
        // GTK 4.14's gtk_list_box_remove_all also destroys the placeholder, so remove the rows one by one.
        while let row = gtk_list_box_get_row_at_index(cast(list), 0) { gtk_list_box_remove(cast(list), cast(row)) }
        rows = transcript.map { line in
            let time = UI.label(clockTime(line.time), classes: ["caption", "numeric"])
            let now = UI.label(SubtitleTimingText.now, classes: ["caption", "accent"])
            gtk_widget_set_visible(now, model.activeCueIDs.contains(line.id) ? 1 : 0)
            let heading = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 6, [time, now])
            let text = UI.label(line.text)
            gtk_label_set_wrap(cast(text), 1); gtk_label_set_xalign(cast(text), 0)
            let body = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 4, [heading, text])
            gtk_widget_set_hexpand(body, 1)
            let start = line.time
            let jump = UI.iconButton("media-playback-start-symbolic", tooltip: SubtitleTimingText.jump) { [weak model] in
                model?.seek(start)
            }
            UI.setAccessibleLabel(jump, "Jump to subtitle at \(clockTime(start))")
            gtk_widget_set_valign(jump, GTK_ALIGN_START)
            let content = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [body, jump])
            for side in [gtk_widget_set_margin_top, gtk_widget_set_margin_bottom, gtk_widget_set_margin_start, gtk_widget_set_margin_end] {
                side(content, 8)
            }
            let row = gtk_list_box_row_new()!
            gtk_list_box_row_set_child(cast(row), content)
            gtk_list_box_append(cast(list), row)
            return (line.id, row, time, now)
        }
        applyingSelection = false
        select(model.selectedCueID)
        scrollToCurrent()
    }

    private func select(_ id: Int?) {
        guard !destroyed else { return }
        applyingSelection = true
        if let id, let row = rows.first(where: { $0.id == id })?.row { gtk_list_box_select_row(cast(list), cast(row)) }
        else { gtk_list_box_unselect_all(cast(list)) }
        applyingSelection = false
    }

    private func rebuildExport(noCues: Bool, styled: Bool, busy: Bool, hasTrack: Bool) {
        guard !destroyed else { return }
        gtk_menu_button_set_label(cast(exportButton), SubtitleTimingText.export(busy: busy))
        gtk_widget_set_sensitive(exportButton, busy || !hasTrack ? 0 : 1)
        let popover = gtk_popover_new()!
        let srt = UI.textButton(SubtitleTimingText.exportSRT, classes: ["flat"]) { [weak model] in
            gtk_popover_popdown(cast(popover)); model?.exportSubtitles()
        }
        gtk_widget_set_sensitive(srt, noCues ? 0 : 1)
        let ass = UI.textButton(SubtitleTimingText.exportStyled, classes: ["flat"]) { [weak model] in
            gtk_popover_popdown(cast(popover)); model?.exportSubtitles(preserveStyles: true)
        }
        gtk_widget_set_sensitive(ass, styled ? 1 : 0)
        gtk_popover_set_child(cast(popover), UI.box(GTK_ORIENTATION_VERTICAL, spacing: 2, [srt, ass]))
        gtk_menu_button_set_popover(cast(exportButton), popover)
    }

    private var canFollow: Bool { model.search.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty }

    private func setFollowing(_ on: Bool) {
        guard following != on else { return }
        following = on
        gtk_toggle_button_set_active(cast(followButton), on ? 1 : 0)
        showFollowing()
    }

    private func showFollowing() {
        guard !destroyed else { return }
        let active = following && canFollow
        gtk_button_set_label(cast(followButton), active ? SubtitleTimingText.following : SubtitleTimingText.follow)
        gtk_widget_set_sensitive(followButton, canFollow ? 1 : 0)
        gtk_widget_set_tooltip_text(followButton, canFollow ? SubtitleTimingText.followHelp : SubtitleTimingText.followDisabledHelp)
        if gtk_toggle_button_get_active(cast(followButton)) != (following ? 1 : 0) {
            gtk_toggle_button_set_active(cast(followButton), following ? 1 : 0)
        }
    }

    /// Keeps the current line centred once per line change while following, as the episode sidebar does.
    private func scrollToCurrent(attempts: Int = 10) {
        guard following, canFollow, model.showSubtitles else { return }
        scrollRequest?.cancel()
        scrollRequest = GLibScheduler.shared.schedule(after: 0.05) { [weak self] in
            guard let self, !self.destroyed, let id = self.model.currentCueID,
                  let row = self.rows.first(where: { $0.id == id })?.row else { return }
            var bounds = graphene_rect_t()
            guard gtk_widget_get_mapped(row) != 0, gtk_widget_compute_bounds(row, self.list, &bounds) != 0 else {
                if attempts > 1 { self.scrollToCurrent(attempts: attempts - 1) }
                return
            }
            let adjustment = gtk_scrolled_window_get_vadjustment(cast(self.scroller))
            let center = Double(bounds.origin.y + bounds.size.height / 2)
            gtk_adjustment_set_value(adjustment, center - gtk_adjustment_get_page_size(adjustment) / 2)
        }
    }
}
