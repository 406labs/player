import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerPresentation

/// Card frames turned into textures. A rebuild shows a frame it already has at once,
/// and a frame that arrives after a newer rebuild is dropped.
final class HistoryFrames {
    private struct Key: Hashable { let url: URL; let time: Double }

    private var textures: [Key: OpaquePointer] = [:]
    private var requested: Set<Key> = []
    private var loads: [Task<Void, Never>] = []
    private var generation = 0
    private var closed = false

    /// Starts a rebuild: pending frames are cancelled, which stops their ffmpeg.
    func beginRebuild() {
        generation += 1
        loads.forEach { $0.cancel() }
        loads = []
        requested = []
    }

    /// Lets go of the frames no card asked for since `beginRebuild`.
    func endRebuild() {
        for (key, texture) in textures where !requested.contains(key) {
            g_object_unref(gpointer(texture))
            textures[key] = nil
        }
    }

    /// Shows the frame for `entry` in `picture` now if it is known, otherwise once ffmpeg returns one.
    func load(_ entry: PlaybackHistoryEntry, into picture: Widget) {
        let time = floor(HistoryStill.sampleTime(for: entry))
        let key = Key(url: entry.url, time: time)
        requested.insert(key)
        if let texture = textures[key] { show(texture, in: picture); return }
        let generation = generation
        loads.append(Task.detached(priority: .utility) { [weak self] in
            guard let data = await HistoryStill.shared.frame(media: entry.url, time: time) else { return }
            GLibScheduler.shared.perform { [weak self] in
                guard let self, !self.closed, generation == self.generation, let texture = UI.texture(data) else { return }
                if let old = self.textures[key] { g_object_unref(gpointer(old)) }
                self.textures[key] = texture
                self.show(texture, in: picture)
            }
        })
    }

    /// Cancels pending frames and releases every texture; called when the page goes away.
    func close() {
        closed = true
        beginRebuild()
        endRebuild()
    }

    private func show(_ texture: OpaquePointer, in picture: Widget) {
        gtk_picture_set_paintable(cast(picture), texture)
        gtk_widget_set_visible(picture, 1)
    }
}

/// One folder of the history: its last-played file with a frame, progress and actions,
/// and below it either the folder's files or, while searching, the matching entries.
final class HistoryCard {
    let widget: Widget
    private let model: PlayerModel
    private let folder: PlaybackHistoryFolder
    private let searching: Bool
    private let toggled: () -> Void
    private let lower: Widget
    private let filesButton: Widget
    private var expanded: Bool
    /// Identifies the folder listing in flight, so a stale one is dropped.
    private var load: UUID?
    private var listing: Task<Void, Never>?
    /// Set when the page replaces this card or goes away.
    private var retired = false

    init(folder: PlaybackHistoryFolder, model: PlayerModel, frames: HistoryFrames, searching: Bool,
         expanded: Bool, toggled: @escaping () -> Void) {
        self.folder = folder
        self.model = model
        self.searching = searching
        self.expanded = expanded
        self.toggled = toggled
        let entry = folder.lastPlayed
        let state = HistoryCardState(entry: entry)
        let path = folder.id.path

        let placeholder = gtk_image_new_from_icon_name("video-x-generic-symbolic")!
        gtk_image_set_pixel_size(cast(placeholder), 48)
        gtk_widget_add_css_class(placeholder, "dim-label")
        gtk_widget_set_size_request(placeholder, 220, 124)
        let picture = gtk_picture_new()!
        gtk_picture_set_content_fit(cast(picture), GTK_CONTENT_FIT_COVER)
        gtk_picture_set_can_shrink(cast(picture), 1)
        gtk_widget_set_visible(picture, 0)
        let artwork = gtk_overlay_new()!
        gtk_overlay_set_child(cast(artwork), placeholder)
        gtk_overlay_add_overlay(cast(artwork), picture)
        gtk_widget_set_overflow(artwork, GTK_OVERFLOW_HIDDEN)
        gtk_widget_add_css_class(artwork, "view")
        frames.load(entry, into: picture)

        let show = UI.label(state.show, classes: ["title-2"])
        gtk_label_set_xalign(cast(show), 0)
        gtk_label_set_wrap(cast(show), 1)
        gtk_label_set_lines(cast(show), 2)
        gtk_label_set_ellipsize(cast(show), PANGO_ELLIPSIZE_END)
        gtk_widget_set_hexpand(show, 1)
        gtk_widget_set_tooltip_text(show, path)
        let date = UI.label(state.date, classes: ["caption", "dim-label"])
        let remove = UI.iconButton("user-trash-symbolic", tooltip: "Remove this folder from history") { [weak model] in
            model?.removeHistoryFolder(folder.id)
        }
        gtk_widget_set_valign(remove, GTK_ALIGN_CENTER)
        let header = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 10, [show, date, remove])

        let episode = UI.label(state.episode, classes: ["dim-label"])
        gtk_label_set_xalign(cast(episode), 0)
        gtk_label_set_ellipsize(cast(episode), PANGO_ELLIPSIZE_END)
        gtk_widget_set_tooltip_text(episode, entry.url.lastPathComponent)

        let pathLabel = UI.label(HistoryLabels.abbreviated(path), classes: ["caption"])
        gtk_label_set_ellipsize(cast(pathLabel), PANGO_ELLIPSIZE_MIDDLE)
        let reveal = gtk_button_new()!
        gtk_button_set_child(cast(reveal), UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 5, [
            gtk_image_new_from_icon_name("folder-symbolic"), pathLabel
        ]))
        gtk_widget_add_css_class(reveal, "flat")
        gtk_widget_add_css_class(reveal, "dim-label")
        gtk_widget_set_halign(reveal, GTK_ALIGN_START)
        gtk_widget_set_tooltip_text(reveal, "Open \(path) in Files")
        UI.setAccessibleLabel(reveal, "Open \(path) in Files")
        onSignal(raw(reveal), "clicked") { [weak model] in
            guard let model, !model.revealFolder(folder.id) else { return }
            model.notice = "Could not open \(path) in Files."
        }
        let titles = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 4, [header, episode, reveal])

        let progress = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 5)
        if let fraction = state.fraction {
            let bar = gtk_progress_bar_new()!
            gtk_progress_bar_set_fraction(cast(bar), fraction)
            UI.append(progress, bar)
        }
        let facts = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [UI.label(state.time, classes: ["numeric"])])
        if state.bookmarkCount > 0 { UI.append(facts, Self.bookmarkBadge(state.bookmarkCount)) }
        let spacer = UI.box(GTK_ORIENTATION_HORIZONTAL)
        gtk_widget_set_hexpand(spacer, 1)
        UI.append(facts, spacer)
        if let completion = state.completion {
            let label = UI.label(completion)
            if entry.isFinished {
                UI.append(facts, UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 4, [gtk_image_new_from_icon_name("object-select-symbolic"), label]))
            } else {
                UI.append(facts, label)
            }
        }
        gtk_widget_add_css_class(facts, "caption")
        gtk_widget_add_css_class(facts, "dim-label")
        UI.append(progress, facts)

        let play = gtk_button_new()!
        let playContent = adw_button_content_new()!
        adw_button_content_set_icon_name(cast(playContent), state.playIcon)
        adw_button_content_set_label(cast(playContent), state.playLabel)
        gtk_button_set_child(cast(play), playContent)
        gtk_widget_add_css_class(play, "pill")
        gtk_widget_add_css_class(play, "suggested-action")
        gtk_widget_set_tooltip_text(play, state.playTooltip)
        UI.setAccessibleLabel(play, "\(state.playLabel) in \(state.show)")
        onSignal(raw(play), "clicked") { [weak model] in model?.continueWatching(folder) }
        filesButton = gtk_button_new()!
        gtk_widget_add_css_class(filesButton, "pill")
        let actions = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 12, [play, filesButton])

        let details = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 13, [titles, progress, actions])
        gtk_widget_set_hexpand(details, 1)
        gtk_widget_set_margin_top(details, 17); gtk_widget_set_margin_bottom(details, 17)
        gtk_widget_set_margin_start(details, 22); gtk_widget_set_margin_end(details, 22)

        lower = UI.box(GTK_ORIENTATION_VERTICAL)
        widget = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 0, [
            UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 0, [artwork, details]), lower
        ])
        gtk_widget_add_css_class(widget, "card")
        gtk_widget_set_overflow(widget, GTK_OVERFLOW_HIDDEN)

        onSignal(raw(filesButton), "clicked") { [weak self] in self?.toggle() }
        showLower()
    }

    /// Stops a folder listing in flight; the card's widgets are about to go away.
    func retire() {
        retired = true
        listing?.cancel()
    }

    private func toggle() {
        expanded.toggle()
        toggled()
        showLower()
    }

    /// The folder's files while expanded, the matching entries while searching, otherwise nothing.
    private func showLower() {
        listing?.cancel(); listing = nil; load = nil
        let content = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 6, [UI.label(expanded ? "Hide Files" : "See Files")])
        UI.append(content, gtk_image_new_from_icon_name(expanded ? "pan-up-symbolic" : "pan-down-symbolic"))
        gtk_button_set_child(cast(filesButton), content)
        UI.setAccessibleLabel(filesButton, expanded ? "Hide Files, expanded" : "See Files, collapsed")
        UI.removeAll(lower)
        if expanded {
            UI.append(lower, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL))
            let files = section()
            UI.append(lower, files)
            loadFiles(into: files)
        } else if searching {
            UI.append(lower, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL))
            let rows = section()
            for match in folder.entries {
                UI.append(rows, row(HistoryFileRowState(url: match.url, entry: match, record: nil, lastPlayed: folder.lastPlayed),
                                    entry: match))
            }
            UI.append(lower, rows)
        }
    }

    private func section() -> Widget {
        let box = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 0)
        gtk_widget_set_margin_top(box, 10); gtk_widget_set_margin_bottom(box, 10)
        gtk_widget_set_margin_start(box, 14); gtk_widget_set_margin_end(box, 14)
        return box
    }

    private func loadFiles(into box: Widget) {
        let spinner = gtk_spinner_new()!
        gtk_spinner_start(cast(spinner))
        UI.append(box, UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [spinner, UI.label("Loading folder…", classes: ["dim-label"])]))
        let id = UUID()
        load = id
        let anchor = folder.lastPlayed.url
        let storage = model.environment.storage
        listing = Task.detached(priority: .userInitiated) { [weak self] in
            let result: Result<[HistoryFolderFile], Error>
            do {
                result = .success(try await HistoryFolderFile.load(beside: anchor, records: storage.playbackRecords,
                                                                    attribute: storage.playbackAttribute))
            } catch {
                result = .failure(error)
            }
            guard !Task.isCancelled else { return }
            GLibScheduler.shared.perform { [weak self] in
                guard let self, !self.retired, self.load == id else { return }
                self.show(result, in: box)
            }
        }
    }

    private func show(_ result: Result<[HistoryFolderFile], Error>, in box: Widget) {
        UI.removeAll(box)
        switch result {
        case .failure(let error):
            let message = UI.label(HistoryFolderFile.readFailure(error), classes: ["caption", "dim-label"])
            gtk_label_set_wrap(cast(message), 1)
            gtk_label_set_xalign(cast(message), 0)
            gtk_widget_set_margin_start(message, 8); gtk_widget_set_margin_end(message, 8)
            UI.append(box, message)
        case .success(let files):
            // Folder files first, then history entries whose file is gone so they can still be removed.
            let history = model.history.filter { $0.url.deletingLastPathComponent().standardizedFileURL == folder.id }
            let rows = HistoryFolderFile.rows(files, history: history)
            let title = UI.label("Folder files", classes: ["heading"])
            let header = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 6, [
                title, UI.label("\(rows.count)", classes: ["caption", "dim-label", "numeric"])
            ])
            gtk_widget_set_margin_start(header, 8); gtk_widget_set_margin_bottom(header, 5)
            UI.append(box, header)
            for file in rows {
                let state = HistoryFileRowState(url: file.url, entry: file.entry, record: file.record, lastPlayed: folder.lastPlayed)
                UI.append(box, row(state, entry: file.entry))
            }
        }
    }

    // MARK: - File rows

    private func row(_ state: HistoryFileRowState, entry: PlaybackHistoryEntry?) -> Widget {
        let icon = gtk_image_new()!
        if let name = state.icon.name { gtk_image_set_from_icon_name(cast(icon), name) }
        gtk_widget_set_size_request(icon, 18, -1)
        gtk_widget_add_css_class(icon, state.latest ? "accent" : "dim-label")
        let title = UI.label(state.title)
        gtk_label_set_xalign(cast(title), 0)
        gtk_label_set_ellipsize(cast(title), PANGO_ELLIPSIZE_MIDDLE)
        if state.latest { gtk_widget_add_css_class(title, "heading") }
        let items = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 10, [icon, title])
        if state.latest { UI.append(items, UI.label("Last played", classes: ["caption", "dim-label"])) }
        let spacer = UI.box(GTK_ORIENTATION_HORIZONTAL)
        gtk_widget_set_hexpand(spacer, 1)
        UI.append(items, spacer)
        if state.bookmarkCount > 0 { UI.append(items, Self.bookmarkBadge(state.bookmarkCount)) }
        if let fraction = state.fraction {
            let bar = gtk_progress_bar_new()!
            gtk_progress_bar_set_fraction(cast(bar), fraction)
            gtk_widget_set_size_request(bar, 54, -1)
            gtk_widget_set_valign(bar, GTK_ALIGN_CENTER)
            UI.append(items, bar)
        }
        if let status = state.status { UI.append(items, UI.label(status, classes: ["caption", "dim-label", "numeric"])) }

        let open = gtk_button_new()!
        gtk_button_set_child(cast(open), items)
        gtk_widget_add_css_class(open, "flat")
        gtk_widget_set_hexpand(open, 1)
        gtk_widget_set_sensitive(open, state.available ? 1 : 0)
        gtk_widget_set_tooltip_text(open, state.tooltip)
        UI.setAccessibleLabel(open, state.accessibleLabel)
        let url = state.url
        onSignal(raw(open), "clicked") { [weak model] in model?.open(url) }

        let menu = gtk_menu_button_new()!
        gtk_menu_button_set_icon_name(cast(menu), "view-more-symbolic")
        gtk_widget_add_css_class(menu, "flat")
        gtk_widget_set_valign(menu, GTK_ALIGN_CENTER)
        gtk_widget_set_tooltip_text(menu, "File options")
        UI.setAccessibleLabel(menu, "Options for \(url.deletingPathExtension().lastPathComponent)")
        let model = fileMenu(state, entry: entry)
        gtk_menu_button_set_menu_model(cast(menu), UnsafeMutablePointer(model))
        g_object_unref(gpointer(model))

        let row = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 4, [open, menu])
        installActions(on: row, state: state, entry: entry)
        return row
    }

    /// "Open at Bookmark" when the file has bookmarks, "Show in Files", and "Remove from History" for a history entry.
    private func fileMenu(_ state: HistoryFileRowState, entry: PlaybackHistoryEntry?) -> OpaquePointer {
        let menu = g_menu_new()!
        if !state.bookmarkItems.isEmpty {
            let bookmarks = g_menu_new()!
            for bookmark in state.bookmarkItems {
                let item = g_menu_item_new(bookmark.title, nil)!
                g_menu_item_set_action_and_target_value(item, "file.bookmark", g_variant_new_double(bookmark.time))
                g_menu_append_item(bookmarks, item)
                g_object_unref(gpointer(item))
            }
            g_menu_append_submenu(menu, "Open at Bookmark", cast(bookmarks))
            g_object_unref(gpointer(bookmarks))
        }
        g_menu_append(menu, "Show in Files", "file.reveal")
        if entry != nil { g_menu_append(menu, "Remove from History", "file.remove") }
        return menu
    }

    private func installActions(on row: Widget, state: HistoryFileRowState, entry: PlaybackHistoryEntry?) {
        let group = g_simple_action_group_new()!
        let map = OpaquePointer(group)
        let url = state.url
        let time = g_variant_type_new("d")
        defer { g_variant_type_free(time) }
        let bookmark = addAction("bookmark", parameterType: time, to: map) { [weak model] parameter in
            guard let parameter else { return }
            model?.open(url, at: g_variant_get_double(OpaquePointer(parameter)))
        }
        let reveal = addAction("reveal", to: map) { [weak model] _ in model?.environment.revealer.reveal([url]) }
        g_simple_action_set_enabled(bookmark, state.available ? 1 : 0)
        g_simple_action_set_enabled(reveal, state.available ? 1 : 0)
        if let entry {
            addAction("remove", to: map) { [weak model] _ in model?.removeHistory(entry) }
        }
        gtk_widget_insert_action_group(row, "file", map)
        g_object_unref(gpointer(group))
    }

    private static func bookmarkBadge(_ count: Int) -> Widget {
        let described = HistoryLabels.bookmarks(count)
        let icon = gtk_image_new_from_icon_name("user-bookmarks-symbolic")!
        let badge = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 4, [icon, UI.label("\(count)", classes: ["numeric", "caption"])])
        gtk_widget_add_css_class(badge, "dim-label")
        gtk_widget_set_valign(badge, GTK_ALIGN_CENTER)
        gtk_widget_set_tooltip_text(badge, described)
        UI.setAccessibleLabel(badge, described)
        return badge
    }
}
