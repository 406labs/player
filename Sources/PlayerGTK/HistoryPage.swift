import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerPresentation

/// Recently played files grouped by folder, newest first, with resume actions.
final class HistoryPage {
    let page: UnsafeMutablePointer<AdwNavigationPage>
    private let model: PlayerModel
    private let content: Widget
    private let openFile: () -> Void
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
        content = UI.box(GTK_ORIENTATION_VERTICAL)
        gtk_widget_set_vexpand(content, 1)
        adw_toolbar_view_set_content(cast(toolbar), content)
        page = adw_navigation_page_new(toolbar, "Player")
        onSignal(raw(content), "destroy") { [weak self] in self?.destroyed = true }
        ObservationBridge(scheduler: GLibScheduler.shared).bind({ [weak model] in model?.history ?? [] }) { [weak self] history in
            self?.show(history)
        }
    }

    private func show(_ history: [PlaybackHistoryEntry]) {
        guard !destroyed else { return }
        UI.removeAll(content)
        guard !history.isEmpty else {
            let status = adw_status_page_new()!
            adw_status_page_set_icon_name(cast(status), "video-x-generic-symbolic")
            adw_status_page_set_title(cast(status), "No Recent Videos")
            adw_status_page_set_description(cast(status), "Open a video, or drop one onto this window.")
            let open = UI.textButton("Open File…", classes: ["pill", "suggested-action"], openFile)
            gtk_widget_set_halign(open, GTK_ALIGN_CENTER)
            adw_status_page_set_child(cast(status), open)
            gtk_widget_set_vexpand(status, 1)
            UI.append(content, status)
            return
        }
        let groups = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 24)
        gtk_widget_set_margin_top(groups, 24); gtk_widget_set_margin_bottom(groups, 24)
        gtk_widget_set_margin_start(groups, 12); gtk_widget_set_margin_end(groups, 12)
        for folder in PlaybackHistoryFolder.groups(in: history, query: "") {
            UI.append(groups, group(folder))
        }
        let clamp = adw_clamp_new()!
        adw_clamp_set_child(cast(clamp), groups)
        let scroller = gtk_scrolled_window_new()!
        gtk_scrolled_window_set_child(cast(scroller), clamp)
        gtk_widget_set_vexpand(scroller, 1)
        UI.append(content, scroller)
    }

    private func group(_ folder: PlaybackHistoryFolder) -> Widget {
        let group = adw_preferences_group_new()!
        adw_preferences_group_set_title(cast(group), folder.id.lastPathComponent)
        adw_preferences_group_set_description(cast(group), folder.id.path)
        let continueTitle = folder.lastPlayed.isFinished ? "Play Next" : "Continue"
        let resume = UI.textButton(continueTitle, classes: ["flat"]) { [weak model] in model?.continueWatching(folder) }
        gtk_widget_set_valign(resume, GTK_ALIGN_CENTER)
        adw_preferences_group_set_header_suffix(cast(group), resume)
        for entry in folder.entries { adw_preferences_group_add(cast(group), row(entry)) }
        return group
    }

    private func row(_ entry: PlaybackHistoryEntry) -> Widget {
        let row = adw_action_row_new()!
        adw_preferences_row_set_title(cast(row), entry.url.deletingPathExtension().lastPathComponent)
        adw_preferences_row_set_use_markup(cast(row), 0)
        let available = entry.isAvailable
        adw_action_row_set_subtitle(cast(row), available ? progress(entry) : "File not found")
        if let count = entry.bookmarkCount, count > 0 { adw_action_row_add_suffix(cast(row), bookmarkCount(count)) }
        if available {
            gtk_list_box_row_set_activatable(cast(row), 1)
            onSignal(raw(row), "activated") { [weak model] in model?.openHistory(entry) }
            let bar = gtk_level_bar_new_for_interval(0, 1)!
            gtk_level_bar_set_value(cast(bar), entry.duration > 0 ? min(1, entry.position / entry.duration) : 0)
            gtk_widget_set_size_request(bar, 80, -1)
            gtk_widget_set_valign(bar, GTK_ALIGN_CENTER)
            adw_action_row_add_suffix(cast(row), bar)
        } else {
            gtk_widget_set_sensitive(row, 0)
        }
        return row
    }

    private func bookmarkCount(_ count: Int) -> Widget {
        let described = count == 1 ? "1 bookmark" : "\(count) bookmarks"
        let icon = gtk_image_new_from_icon_name("user-bookmarks-symbolic")!
        let badge = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 4, [icon, UI.label("\(count)", classes: ["numeric", "caption"])])
        gtk_widget_add_css_class(badge, "dim-label")
        gtk_widget_set_valign(badge, GTK_ALIGN_CENTER)
        gtk_widget_set_tooltip_text(badge, described)
        UI.setAccessibleLabel(badge, described)
        return badge
    }

    private func progress(_ entry: PlaybackHistoryEntry) -> String {
        if entry.isFinished { return "Watched" }
        guard entry.duration > 0 else { return clockTime(entry.position) }
        return "\(clockTime(entry.position)) / \(clockTime(entry.duration))"
    }
}
