import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerPresentation

/// Recently played files as one card per folder, newest first, with search and resume actions.
/// The heading and search field stay put; only the cards are rebuilt when history or the search changes.
final class HistoryPage {
    let page: UnsafeMutablePointer<AdwNavigationPage>
    private let model: PlayerModel
    private let openFile: () -> Void
    private let empty: Widget
    private let scroller: Widget
    private let count: Widget
    private let search: Widget
    private let noMatches: Widget
    private let cardList: Widget
    private let frames = HistoryFrames()
    private var cards: [HistoryCard] = []
    private var query = ""
    /// Folders whose files are showing; cleared whenever the search changes, as on the Mac.
    private var expanded: Set<URL> = []
    /// History changed while the page was hidden; playback saves often, so cards wait until the page shows.
    private var stale = true
    /// Set once GTK destroys the page; history can still change while the application shuts down.
    private var destroyed = false

    /// `menuButton` goes at the end of the header bar.
    init(model: PlayerModel, menuButton: Widget, openFile: @escaping () -> Void) {
        self.model = model
        self.openFile = openFile
        let toolbar = adw_toolbar_view_new()!
        let header = adw_header_bar_new()!
        adw_header_bar_pack_start(cast(header), UI.iconButton("document-open-symbolic", tooltip: "Open a video (Ctrl+O)", openFile))
        adw_header_bar_pack_end(cast(header), menuButton)
        adw_toolbar_view_add_top_bar(cast(toolbar), header)

        empty = adw_status_page_new()!
        adw_status_page_set_icon_name(cast(empty), "video-x-generic-symbolic")
        adw_status_page_set_title(cast(empty), "No Recent Videos")
        adw_status_page_set_description(cast(empty), "Open a video, or drop one onto this window.")
        let open = UI.textButton("Open File…", classes: ["pill", "suggested-action"], openFile)
        gtk_widget_set_halign(open, GTK_ALIGN_CENTER)
        adw_status_page_set_child(cast(empty), open)
        gtk_widget_set_vexpand(empty, 1)

        let title = UI.label("History", classes: ["title-1"])
        count = UI.label("", classes: ["dim-label", "numeric"])
        gtk_widget_set_valign(count, GTK_ALIGN_BASELINE_FILL)
        gtk_widget_set_valign(title, GTK_ALIGN_BASELINE_FILL)
        let spacer = UI.box(GTK_ORIENTATION_HORIZONTAL)
        gtk_widget_set_hexpand(spacer, 1)
        let clear = UI.iconButton("user-trash-symbolic", tooltip: "Clear all history") { [weak model] in model?.clearHistory() }
        gtk_widget_set_valign(clear, GTK_ALIGN_CENTER)
        let heading = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 10, [title, count, spacer, clear])

        var changed: (String) -> Void = { _ in }
        search = UI.searchEntry(placeholder: "Search history · words in any order") { changed($0) }
        gtk_widget_set_tooltip_text(search, "Search shows, episodes, chapters, filenames, and folders using words in any order.")
        UI.setAccessibleLabel(search, "Search history")

        let noMatchesTitle = UI.label("No matching files", classes: ["title-4"])
        let noMatchesHint = UI.label("Try fewer words or a different filename or folder.", classes: ["dim-label"])
        var clearSearch: () -> Void = {}
        let clearButton = UI.textButton("Clear search", classes: ["pill"]) { clearSearch() }
        gtk_widget_set_halign(clearButton, GTK_ALIGN_CENTER)
        gtk_widget_set_margin_top(clearButton, 6)
        noMatches = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 8, [noMatchesTitle, noMatchesHint, clearButton])
        gtk_widget_set_margin_top(noMatches, 32); gtk_widget_set_margin_bottom(noMatches, 32)

        cardList = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 16)
        let column = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 28, [heading, search, noMatches, cardList])
        gtk_widget_set_margin_top(column, 32); gtk_widget_set_margin_bottom(column, 32)
        gtk_widget_set_margin_start(column, 32); gtk_widget_set_margin_end(column, 32)
        let clamp = adw_clamp_new()!
        adw_clamp_set_maximum_size(cast(clamp), 960)
        adw_clamp_set_tightening_threshold(cast(clamp), 960)
        adw_clamp_set_child(cast(clamp), column)
        scroller = gtk_scrolled_window_new()!
        gtk_scrolled_window_set_policy(cast(scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC)
        gtk_scrolled_window_set_child(cast(scroller), clamp)
        gtk_widget_set_vexpand(scroller, 1)

        let content = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 0, [empty, scroller])
        adw_toolbar_view_set_content(cast(toolbar), content)
        page = adw_navigation_page_new(toolbar, "Player")

        changed = { [weak self] text in self?.searchChanged(text) }
        clearSearch = { [weak self] in self?.clearSearch() }
        onSignal(raw(content), "map") { [weak self] in
            guard let self else { return }
            if self.stale { self.rebuild() }
            gtk_widget_grab_focus(self.search)
        }
        onSignal(raw(content), "destroy") { [weak self] in
            guard let self else { return }
            self.destroyed = true
            self.cards.forEach { $0.retire() }
            self.frames.close()
        }
        ObservationBridge(scheduler: GLibScheduler.shared).bind({ [weak model] in model?.history ?? [] }) { [weak self] _ in
            guard let self, !self.destroyed else { return }
            if gtk_widget_get_mapped(content) != 0 { self.rebuild() } else { self.stale = true }
        }
    }

    private func searchChanged(_ text: String) {
        guard text != query else { return }
        query = text
        expanded.removeAll()
        rebuild()
    }

    /// Empties the field and shows every folder at once, without waiting for the field's typing delay.
    private func clearSearch() {
        searchChanged("")
        gtk_editable_set_text(OpaquePointer(search), "")
    }

    private func rebuild() {
        guard !destroyed else { return }
        stale = false
        let history = model.history
        gtk_widget_set_visible(empty, history.isEmpty ? 1 : 0)
        gtk_widget_set_visible(scroller, history.isEmpty ? 0 : 1)
        let searching = !WordSearch(query).isEmpty
        let folders = PlaybackHistoryFolder.groups(in: history, query: query)
        let matches = folders.reduce(0) { $0 + $1.entries.count }
        gtk_label_set_text(cast(count), HistoryLabels.heading(total: history.count, matches: matches, searching: searching))
        gtk_widget_set_visible(noMatches, folders.isEmpty && !history.isEmpty ? 1 : 0)

        cards.forEach { $0.retire() }
        UI.removeAll(cardList)
        frames.beginRebuild()
        cards = folders.map { folder in
            let id = folder.id
            return HistoryCard(folder: folder, model: model, frames: frames, searching: searching,
                               expanded: expanded.contains(id)) { [weak self] in
                self?.expanded.formSymmetricDifference([id])
            }
        }
        frames.endRebuild()
        cards.forEach { UI.append(cardList, $0.widget) }
    }
}
