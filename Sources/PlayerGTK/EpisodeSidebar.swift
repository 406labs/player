import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerPresentation

/// The playable files in the playing file's folder, beside the player, with each file's progress.
/// It wraps the player's content, so it stays put while fullscreen moves the controls.
final class EpisodeSidebar {
    /// The split view holding the sidebar and `content`.
    let widget: Widget
    private let model: PlayerModel
    private let folderLabel: Widget
    private let search: Widget
    private let list: Widget
    private let placeholder: Widget
    private let scroller: Widget
    private let countLabel: Widget
    private let spinner: Widget
    private let errorLabel: Widget
    private var query = ""
    private var folder: URL?
    private var rows: [Row] = []
    private var clock: SchedulerToken?
    private var scrollRequest: SchedulerToken?
    /// Set once GTK destroys the sidebar; the model can still change while the application shuts down.
    private var destroyed = false

    /// The widgets of one row that change while its file plays.
    private struct Row {
        let url: URL
        let row: Widget
        let icon: Widget
        let title: Widget
        let status: Widget
        let percent: Widget
        let progress: Widget
    }

    init(model: PlayerModel, content: Widget) {
        self.model = model
        let title = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 6, [
            gtk_image_new_from_icon_name("view-list-symbolic"), UI.label("Episodes", classes: ["heading"])
        ])
        gtk_widget_set_hexpand(title, 1)
        let refresh = UI.iconButton("view-refresh-symbolic", tooltip: "Refresh folder") { [weak model] in model?.refreshEpisodes() }
        UI.setAccessibleLabel(refresh, "Refresh episode folder")
        let close = UI.iconButton("window-close-symbolic", tooltip: "Close episodes (Ctrl+E)") { [weak model] in model?.showEpisodes = false }
        let header = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 4, [title, refresh, close])
        gtk_widget_set_margin_top(header, 8); gtk_widget_set_margin_start(header, 12); gtk_widget_set_margin_end(header, 8)

        folderLabel = UI.label("", classes: ["caption", "dim-label"])
        gtk_label_set_xalign(cast(folderLabel), 0)
        gtk_label_set_ellipsize(cast(folderLabel), PANGO_ELLIPSIZE_MIDDLE)
        gtk_widget_set_margin_start(folderLabel, 12); gtk_widget_set_margin_end(folderLabel, 12)

        var changed: (String) -> Void = { _ in }
        search = UI.searchEntry(placeholder: "Search episodes") { changed($0) }
        gtk_widget_set_margin_top(search, 6); gtk_widget_set_margin_bottom(search, 12)
        gtk_widget_set_margin_start(search, 12); gtk_widget_set_margin_end(search, 12)

        list = gtk_list_box_new()
        gtk_widget_add_css_class(list, "navigation-sidebar")
        // Only the playing row is selectable, so the selection marks it and nothing else.
        gtk_list_box_set_selection_mode(cast(list), GTK_SELECTION_SINGLE)
        placeholder = UI.label("", classes: ["dim-label"])
        gtk_widget_set_margin_top(placeholder, 20); gtk_widget_set_margin_bottom(placeholder, 20)
        gtk_list_box_set_placeholder(cast(list), placeholder)
        scroller = UI.scrolledList(list)

        countLabel = UI.label("", classes: ["caption", "dim-label"])
        spinner = gtk_spinner_new()
        let spacer = UI.spacer()
        let current = UI.textButton("Current episode", classes: ["flat", "caption"]) {}
        gtk_widget_set_tooltip_text(current, "Show the playing episode")
        let footer = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 6, [countLabel, spinner, spacer, current])
        gtk_widget_set_margin_top(footer, 6); gtk_widget_set_margin_bottom(footer, 6)
        gtk_widget_set_margin_start(footer, 12); gtk_widget_set_margin_end(footer, 8)

        errorLabel = UI.label("", classes: ["caption", "dim-label"])
        gtk_label_set_wrap(cast(errorLabel), 1)
        gtk_label_set_xalign(cast(errorLabel), 0)
        gtk_widget_set_margin_start(errorLabel, 12); gtk_widget_set_margin_end(errorLabel, 12)
        gtk_widget_set_margin_bottom(errorLabel, 10)

        let sidebar = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 0, [
            header, folderLabel, search, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), scroller,
            gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), footer, errorLabel
        ])

        widget = adw_overlay_split_view_new()
        adw_overlay_split_view_set_sidebar_position(cast(widget), GTK_PACK_START)
        adw_overlay_split_view_set_collapsed(cast(widget), 0)
        adw_overlay_split_view_set_min_sidebar_width(cast(widget), 281)
        adw_overlay_split_view_set_max_sidebar_width(cast(widget), 281)
        adw_overlay_split_view_set_sidebar(cast(widget), sidebar)
        adw_overlay_split_view_set_content(cast(widget), content)
        adw_overlay_split_view_set_show_sidebar(cast(widget), 0)

        changed = { [weak self] text in self?.searchChanged(text) }
        onSignal(raw(current), "clicked") { [weak self] in self?.showCurrentEpisode() }
        onPointerSignal(raw(list), "row-activated") { [weak self] row in
            guard let self, let row else { return }
            let index = Int(gtk_list_box_row_get_index(cast(row)))
            if self.rows.indices.contains(index) { self.model.openEpisode(self.rows[index].url) }
        }
        onSignal(raw(widget), "destroy") { [weak self] in
            self?.destroyed = true
            self?.clock?.cancel()
            self?.scrollRequest?.cancel()
        }
        bind()
    }

    private func bind() {
        let bridge = ObservationBridge(scheduler: GLibScheduler.shared)
        bridge.bind({ [weak model] in model?.showEpisodes ?? false }) { [weak self] show in
            guard let self, !self.destroyed else { return }
            adw_overlay_split_view_set_show_sidebar(cast(self.widget), show ? 1 : 0)
            if show && self.query.isEmpty { self.scrollToCurrent() }
        }
        // Saved progress changes on every save during playback; refresh the rows in place so the
        // list keeps the user's scroll position instead of being rebuilt and recentred.
        bridge.bind({ [weak model] in model?.episodeRecords ?? [:] }) { [weak self] _ in
            guard let self, !self.destroyed else { return }
            for row in self.rows { self.show(self.state(for: row.url), in: row) }
        }
        bridge.bind({ [weak model] in (model?.folderQueue?.files ?? [], model?.media) }) { [weak self] files, media in
            guard let self, !self.destroyed else { return }
            let folder = media?.deletingLastPathComponent()
            // A new folder starts with the full list, as on the Mac.
            if folder != self.folder { self.folder = folder; self.clearSearch() }
            gtk_label_set_text(cast(self.folderLabel), folder?.lastPathComponent ?? "Current folder")
            gtk_label_set_text(cast(self.countLabel), HistoryLabels.fileCount(files.count))
            self.rebuild()
            if self.model.showEpisodes && self.query.isEmpty { self.scrollToCurrent() }
        }
        bridge.bind({ [weak model] in (model?.loaded ?? false, model?.paused ?? true, model?.duration ?? 0) }) { [weak self] _ in
            self?.updateCurrentRow()
        }
        clock = model.playbackProgress.changed.subscribe { [weak self] in self?.updateCurrentRow() }
        bridge.bind({ [weak model] in model?.episodesLoading ?? false }) { [weak self] loading in
            guard let self, !self.destroyed else { return }
            gtk_widget_set_visible(self.spinner, loading ? 1 : 0)
            if loading { gtk_spinner_start(cast(self.spinner)) } else { gtk_spinner_stop(cast(self.spinner)) }
        }
        bridge.bind({ [weak model] in model?.episodesError }) { [weak self] error in
            guard let self, !self.destroyed else { return }
            gtk_label_set_text(cast(self.errorLabel), error ?? "")
            gtk_widget_set_visible(self.errorLabel, error == nil ? 0 : 1)
        }
    }

    // MARK: - Search

    private func searchChanged(_ text: String) {
        guard text != query else { return }
        query = text
        rebuild()
    }

    /// Empties the field and shows every file at once, without waiting for the field's typing delay.
    private func clearSearch() {
        guard !query.isEmpty else { return }
        query = ""
        rebuild()
        gtk_editable_set_text(OpaquePointer(search), "")
    }

    private func showCurrentEpisode() {
        clearSearch()
        scrollToCurrent()
    }

    // MARK: - Rows

    private func state(for url: URL) -> EpisodeRowState {
        EpisodeRowState(url: url, playing: model.media, record: model.episodeRecords[url],
                        live: model.loaded ? (model.position, model.duration) : nil, paused: model.paused)
    }

    private func rebuild() {
        guard !destroyed else { return }
        let episodes = model.episodes(matching: query)
        // gtk_list_box_remove_all would take the placeholder too.
        for row in rows { gtk_list_box_remove(cast(list), row.row) }
        gtk_label_set_text(cast(placeholder), HistoryLabels.episodeListMessage(for: episodes) ?? "")
        rows = episodes.map(makeRow)
        for row in rows {
            gtk_list_box_append(cast(list), row.row)
            show(state(for: row.url), in: row)
        }
    }

    private func makeRow(_ url: URL) -> Row {
        let icon = gtk_image_new()!
        gtk_widget_set_valign(icon, GTK_ALIGN_START)
        gtk_widget_set_margin_top(icon, 2)
        let title = UI.label(url.deletingPathExtension().lastPathComponent)
        gtk_label_set_xalign(cast(title), 0)
        gtk_label_set_wrap(cast(title), 1)
        gtk_label_set_wrap_mode(cast(title), PANGO_WRAP_WORD_CHAR)
        gtk_label_set_lines(cast(title), 2)
        gtk_label_set_ellipsize(cast(title), PANGO_ELLIPSIZE_END)
        let status = UI.label("", classes: ["caption", "dim-label"])
        gtk_label_set_xalign(cast(status), 0)
        gtk_label_set_ellipsize(cast(status), PANGO_ELLIPSIZE_END)
        gtk_widget_set_hexpand(status, 1)
        let percent = UI.label("", classes: ["caption", "dim-label", "numeric"])
        let progress = gtk_progress_bar_new()!
        let details = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 5, [
            title, UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 4, [status, percent]), progress
        ])
        gtk_widget_set_hexpand(details, 1)
        let content = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 10, [icon, details])
        gtk_widget_set_margin_top(content, 6); gtk_widget_set_margin_bottom(content, 6)
        let row = gtk_list_box_row_new()!
        gtk_list_box_row_set_child(cast(row), content)
        return Row(url: url, row: row, icon: icon, title: title, status: status, percent: percent, progress: progress)
    }

    private func show(_ state: EpisodeRowState, in row: Row) {
        gtk_image_set_from_icon_name(cast(row.icon), state.icon.name)
        if state.current || state.finished { gtk_widget_add_css_class(row.icon, "accent") }
        else { gtk_widget_remove_css_class(row.icon, "accent") }
        if state.current { gtk_widget_add_css_class(row.title, "heading") }
        else { gtk_widget_remove_css_class(row.title, "heading") }
        gtk_label_set_text(cast(row.status), state.detail)
        gtk_label_set_text(cast(row.percent), "\(state.percent)%")
        gtk_widget_set_visible(row.percent, state.percent > 0 ? 1 : 0)
        gtk_progress_bar_set_fraction(cast(row.progress), Double(state.percent) / 100)
        gtk_widget_set_visible(row.progress, state.percent > 0 ? 1 : 0)
        gtk_list_box_row_set_selectable(cast(row.row), state.current ? 1 : 0)
        if state.current { gtk_list_box_select_row(cast(list), cast(row.row)) }
        gtk_widget_set_tooltip_text(row.row, state.tooltip)
        UI.setAccessibleLabel(row.row, state.accessibleLabel)
    }

    /// The playing row follows playback; the rest only change with their saved records.
    private func updateCurrentRow() {
        guard !destroyed, let media = model.media, let row = rows.first(where: { $0.url == media }) else { return }
        show(state(for: media), in: row)
    }

    /// Centers the playing row once the list has been laid out, which takes a frame or two after a rebuild.
    private func scrollToCurrent(attempts: Int = 10) {
        scrollRequest?.cancel()
        scrollRequest = GLibScheduler.shared.schedule(after: 0.05) { [weak self] in
            guard let self, !self.destroyed, let media = self.model.media,
                  let row = self.rows.first(where: { $0.url == media })?.row else { return }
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
