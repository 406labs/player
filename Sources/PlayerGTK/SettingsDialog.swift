import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerEngine
import PlayerPresentation

/// A combo row's choices: the stored values in display order, with their titles.
struct SettingsChoice<Value: Equatable> {
    let values: [Value]
    let titles: [String]

    init(_ values: [Value], title: (Value) -> String) {
        self.values = values
        titles = values.map(title)
    }

    func index(of value: Value) -> UInt32 { UInt32(values.firstIndex(of: value) ?? 0) }

    func value(at index: UInt32) -> Value? { Int(index) < values.count ? values[Int(index)] : nil }
}

/// The Settings window's wording and row states, as on macOS.
enum SettingsText {
    static let quality = SettingsChoice(VideoRenderingQuality.allCases) { $0.title }
    static let nextFile = SettingsChoice(NextFileBehavior.allCases) { $0.title }
    static let storageLimit = SettingsChoice(PlaybackPreferences.fingerprintStorageOptions) { $0 == 0 ? "Don't save" : "\($0) MB" }

    static let qualityCaption = "Applies immediately, including during playback."
    static let softwareRenderingNote = "This computer renders video in software, so Player uses Efficient to avoid picture faults."
    static func qualityDetail(_ quality: VideoRenderingQuality, softwareRendering: Bool) -> String {
        softwareRendering ? quality.detail + " " + softwareRenderingNote : quality.detail
    }
    static let nextFileHeading = "Playing the next file"
    static let nextFileHelp = "Choose what happens when playback finishes. The next file comes from the same folder and resumes from its saved position. Playback stops at the end of the folder."
    static let trackChoicesHelp = "Choosing an audio or subtitle track remembers its language and type for other files, including the next episode. Subtitles Off is remembered too. Each file\u{2019}s saved choices take priority; files without a matching track use their defaults."
    static let untaggedTracks = "Tracks without a language tag cannot be matched across files."
    static let skipHelp = "Skip detected intros and outros. Seek back to watch a skipped segment."

    static func audioSummary(_ preferences: TrackPreferences) -> String {
        "Audio: \(preferences.audio?.summary ?? "File default")"
    }

    static func subtitlesSummary(_ preferences: TrackPreferences) -> String {
        "Subtitles: \(preferences.subtitlesOff ? "Off" : preferences.subtitles?.summary ?? "File default")"
    }

    static func canClearTrackChoices(_ preferences: TrackPreferences) -> Bool { !preferences.isEmpty }

    /// `bytes` is nil until the store has been measured.
    static func storageUsage(_ bytes: Int?) -> String {
        guard let bytes else { return "Used: calculating\u{2026}" }
        return "Used: \(ByteCountFormatter.string(fromByteCount: Int64(bytes), countStyle: .file))"
    }

    static func canClearFingerprints(bytes: Int?, updating: Bool) -> Bool { !updating && (bytes ?? 0) > 0 }

    static func storageHelp(megabytes: Int) -> String {
        megabytes == 0
            ? "Fingerprints aren\u{2019}t saved. Detection still works with nearby episodes."
            : "Save fingerprints to recognize intros and outros. Least recently used data is removed when the cache is full."
    }

    static let appearanceHeading = "Appearance"
    static let appearanceSubtitle = "One theme, two palettes."
    static let themeCaption = "Selecting a theme applies it immediately. Customize both palettes before saving."
    static let resetAppearanceHelp = "Use Mineral in Dark mode. Your saved themes are kept."
    static func editTheme(_ theme: PlayerTheme) -> String { theme.isBuiltIn ? "Customize\u{2026}" : "Edit theme\u{2026}" }
    static func deleteHeading(_ theme: PlayerTheme) -> String { "Delete \u{201C}\(theme.name)\u{201D}?" }
    static let deleteBody = "Player will switch to Mineral. This saved theme will be removed."
}

/// The app owns the process-wide fingerprint budget: it follows the stored limit from launch on,
/// and the store is trimmed to each new limit.
enum FingerprintLimit {
    /// `apply` sets the budget; tests record it instead, because every test in the run shares the process-wide one.
    static func follow(_ preferences: PlaybackPreferences, storage: FingerprintStorage, bridge: ObservationBridge,
                       apply: @escaping (Int) -> Void = { IntroCacheStorage.maximumBytes = $0 }) {
        bridge.bind({ [weak preferences] in preferences?.fingerprintStorageMB }) { megabytes in
            guard let megabytes else { return }
            let bytes = megabytes * 1_000_000
            apply(bytes)
            storage.trim(toBytes: bytes)
        }
    }
}

/// The Settings window: Appearance and Playback pages bound both ways to the shared preferences, so changes
/// made elsewhere, such as the menu or playback remembering a track, show at once. Esc or Ctrl+, close it.
final class SettingsDialog {
    private let dialog: UnsafeMutablePointer<AdwDialog>
    private let preferences: PlaybackPreferences
    private let themes: ThemePreferences
    private let storage: FingerprintStorage
    private let softwareRendering: Bool
    /// False until the store has been measured since the window opened.
    private var measured = false
    /// The theme gallery, one card per theme in `shownThemes` order.
    private let gallery: Widget = gtk_flow_box_new()
    private var shownThemes: [PlayerTheme] = []
    private var cards: [Widget] = []
    private var editor: ThemeEditor?

    init(preferences: PlaybackPreferences, themes: ThemePreferences, storage: FingerprintStorage,
         softwareRendering: Bool, onClosed: @escaping () -> Void) {
        self.softwareRendering = softwareRendering
        self.preferences = preferences
        self.themes = themes
        self.storage = storage
        dialog = adw_preferences_dialog_new()
        storage.refresh()
        let bridge = ObservationBridge(scheduler: GLibScheduler.shared)
        add(appearancePage(bridge))
        add(playbackPage(bridge))

        // Keys never reach the window while a dialog is up, so the dialog closes itself on them.
        let controller = gtk_shortcut_controller_new()
        gtk_event_controller_set_propagation_phase(controller, GTK_PHASE_CAPTURE)
        for trigger in PlayerCommands.command("settings")?.triggers ?? [] {
            addShortcut(controller, trigger) { [weak self] in self?.close(); return true }
        }
        gtk_widget_add_controller(cast(dialog), controller)
        onSignal(raw(dialog), "closed", onClosed)
    }

    func present(in window: Widget) { adw_dialog_present(dialog, window) }

    func close() { adw_dialog_force_close(dialog) }

    private func add(_ page: Widget) { adw_preferences_dialog_add(cast(dialog), cast(page)) }

    // MARK: - Pages

    private func appearancePage(_ bridge: ObservationBridge) -> Widget {
        let modes = SegmentedChoice("Appearance", AppearanceMode.allCases.map { ($0.title, $0) })
        modes.onChange = { [weak self] mode in self?.themes.appearance = mode }
        bridge.bind({ [weak themes] in themes?.appearance }) { mode in if let mode { modes.select(mode) } }
        let header = group(SettingsText.appearanceHeading, description: SettingsText.appearanceSubtitle, [])
        adw_preferences_group_set_header_suffix(cast(header), modes.widget)

        gtk_flow_box_set_selection_mode(cast(gallery), GTK_SELECTION_NONE)
        gtk_flow_box_set_homogeneous(cast(gallery), 1)
        gtk_flow_box_set_min_children_per_line(cast(gallery), 3)
        gtk_flow_box_set_max_children_per_line(cast(gallery), 3)
        gtk_flow_box_set_column_spacing(cast(gallery), 10)
        gtk_flow_box_set_row_spacing(cast(gallery), 10)
        gtk_flow_box_set_activate_on_single_click(cast(gallery), 1)
        onPointerSignal(raw(gallery), "child-activated") { [weak self] child in
            guard let self, let child else { return }
            let index = Int(gtk_flow_box_child_get_index(child.assumingMemoryBound(to: GtkFlowBoxChild.self)))
            if index < self.shownThemes.count { self.themes.skin = self.shownThemes[index].id }
        }

        let edit = UI.textButton("") { [weak self] in self?.editTheme(copy: false) }
        let duplicate = UI.textButton("Duplicate\u{2026}") { [weak self] in self?.editTheme(copy: true) }
        let delete = UI.textButton("Delete\u{2026}") { [weak self] in self?.confirmDelete() }
        let buttons = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [edit, duplicate, UI.spacer(), delete])
        let caption = UI.label(SettingsText.themeCaption, classes: ["dim-label"])
        gtk_label_set_wrap(cast(caption), 1)
        gtk_label_set_xalign(cast(caption), 0)
        let theme = group("Theme", [UI.box(GTK_ORIENTATION_VERTICAL, spacing: 12, [gallery, buttons, caption])])
        bridge.bind({ [weak themes] in themes.map { ($0.allThemes, $0.resolvedMode, $0.skin) } }) { [weak self] state in
            guard let self, let all = state?.0 else { return }
            if all != self.shownThemes { self.showCards(all) }
            for card in self.cards { gtk_widget_queue_draw(card) }
            let selected = self.themes.selectedTheme
            gtk_button_set_label(cast(edit), SettingsText.editTheme(selected))
            gtk_widget_set_visible(duplicate, selected.isBuiltIn ? 0 : 1)
            gtk_widget_set_visible(delete, selected.isBuiltIn ? 0 : 1)
        }

        let reset = UI.textButton("Reset appearance") { [weak self] in self?.themes.resetTheme() }
        gtk_widget_set_tooltip_text(reset, SettingsText.resetAppearanceHelp)
        gtk_widget_set_halign(reset, GTK_ALIGN_END)
        return page("Appearance", icon: "preferences-desktop-appearance-symbolic", [header, theme, group(nil, [reset])])
    }

    /// One drawn card per theme, each in the palette of the current mode.
    private func showCards(_ all: [PlayerTheme]) {
        shownThemes = all
        gtk_flow_box_remove_all(cast(gallery))
        cards = all.enumerated().map { index, theme in
            let card = gtk_drawing_area_new()!
            gtk_widget_set_size_request(card, 150, 80)
            setDrawFunc(card) { [weak self] context in
                guard let self, index < self.shownThemes.count else { return }
                var color = GdkRGBA()
                gtk_widget_get_color(card, &color)
                let outline = ThemeRGBA(red: Double(color.red), green: Double(color.green), blue: Double(color.blue))
                let theme = self.shownThemes[index]
                ThemeDrawing.card(card, context, theme: theme, mode: self.themes.resolvedMode,
                                  selected: theme.id == self.themes.skin, outline: outline)
            }
            gtk_widget_set_tooltip_text(card, theme.name)
            gtk_flow_box_append(cast(gallery), card)
            if let child = gtk_flow_box_get_child_at_index(cast(gallery), Int32(index)) {
                UI.setAccessibleLabel(cast(child), theme.name)
            }
            return card
        }
    }

    private func editTheme(copy: Bool) {
        guard editor == nil else { return }
        let editor = ThemeEditor(theme: themes.draftTheme(copy: copy), mode: themes.resolvedMode, preferences: themes) { [weak self] in
            self?.editor = nil
        }
        self.editor = editor
        editor.present(in: cast(dialog))
    }

    private func confirmDelete() {
        let theme = themes.selectedTheme
        guard !theme.isBuiltIn else { return }
        let alert = adw_alert_dialog_new(SettingsText.deleteHeading(theme), SettingsText.deleteBody)!
        adw_alert_dialog_add_response(cast(alert), "cancel", "Cancel")
        adw_alert_dialog_add_response(cast(alert), "delete", "Delete")
        adw_alert_dialog_set_response_appearance(cast(alert), "delete", ADW_RESPONSE_DESTRUCTIVE)
        adw_alert_dialog_set_default_response(cast(alert), "cancel")
        adw_alert_dialog_set_close_response(cast(alert), "cancel")
        onPointerSignal(raw(alert), "response") { [weak self] response in
            guard let response, String(cString: response.assumingMemoryBound(to: CChar.self)) == "delete" else { return }
            self?.themes.deleteTheme(id: theme.id)
        }
        adw_dialog_present(alert, cast(dialog))
    }

    private func playbackPage(_ bridge: ObservationBridge) -> Widget {
        let quality = combo("Rendering quality", SettingsText.quality, bridge, \.videoRenderingQuality)
        let softwareRendering = self.softwareRendering
        bind(bridge, { $0.videoRenderingQuality }) {
            adw_action_row_set_subtitle(cast(quality), SettingsText.qualityDetail($0, softwareRendering: softwareRendering))
        }
        let rendering = group("Video rendering", description: SettingsText.qualityCaption, [quality])

        let behavior = group("Playback behavior", [
            toggle("Remember volume between launches", bridge, \.rememberVolume),
            row(SettingsText.nextFileHeading, subtitle: SettingsText.nextFileHelp),
            combo("When a file finishes", SettingsText.nextFile, bridge, \.nextFileBehavior)
        ])

        let audio = row(""), subtitles = row("")
        let clearChoices = UI.textButton("Clear remembered choices") { [weak self] in self?.preferences.trackPreferences = TrackPreferences() }
        gtk_widget_set_valign(clearChoices, GTK_ALIGN_CENTER)
        let untagged = row("", subtitle: SettingsText.untaggedTracks, suffix: clearChoices)
        bind(bridge, { $0.trackPreferences }) { tracks in
            adw_preferences_row_set_title(cast(audio), SettingsText.audioSummary(tracks))
            adw_preferences_row_set_title(cast(subtitles), SettingsText.subtitlesSummary(tracks))
            gtk_widget_set_sensitive(clearChoices, SettingsText.canClearTrackChoices(tracks) ? 1 : 0)
        }
        let choices = group("Audio and subtitle choices", description: SettingsText.trackChoicesHelp, [
            toggle("Remember choices for new files", bridge, \.rememberTrackChoices), audio, subtitles, untagged
        ])

        let limit = combo("Fingerprint storage limit", SettingsText.storageLimit, bridge, \.fingerprintStorageMB)
        bind(bridge, { $0.fingerprintStorageMB }) { adw_action_row_set_subtitle(cast(limit), SettingsText.storageHelp(megabytes: $0)) }
        let clearFingerprints = UI.textButton("Clear stored fingerprints") { [weak self] in self?.storage.clear() }
        gtk_widget_set_valign(clearFingerprints, GTK_ALIGN_CENTER)
        let usage = row(SettingsText.storageUsage(nil), suffix: clearFingerprints)
        bridge.bind({ [weak self] in self.map { ($0.storage.usageBytes, $0.storage.updating) } }) { [weak self] state in
            guard let self, let state else { return }
            let (bytes, updating) = state
            if !updating { self.measured = true }
            let known = self.measured ? bytes : nil
            adw_preferences_row_set_title(cast(usage), SettingsText.storageUsage(known))
            gtk_widget_set_sensitive(clearFingerprints, SettingsText.canClearFingerprints(bytes: known, updating: updating) ? 1 : 0)
        }
        let intros = group("Intros and outros", description: SettingsText.skipHelp, [
            toggle("Automatically skip intros", bridge, \.autoSkipIntros),
            toggle("Automatically skip outros", bridge, \.autoSkipOutros),
            limit, usage
        ])

        let restore = UI.textButton("Restore playback defaults") { [weak self] in self?.preferences.resetPlayback() }
        gtk_widget_set_halign(restore, GTK_ALIGN_START)
        return page("Playback", icon: "media-playback-start-symbolic",
                    [rendering, behavior, choices, intros, group(nil, [restore])])
    }

    // MARK: - Rows

    private func page(_ title: String, icon: String, _ groups: [Widget]) -> Widget {
        let page = adw_preferences_page_new()!
        adw_preferences_page_set_title(cast(page), title)
        adw_preferences_page_set_icon_name(cast(page), icon)
        for group in groups { adw_preferences_page_add(cast(page), cast(group)) }
        return page
    }

    private func group(_ title: String?, description: String? = nil, _ rows: [Widget]) -> Widget {
        let group = adw_preferences_group_new()!
        if let title { adw_preferences_group_set_title(cast(group), title) }
        if let description { adw_preferences_group_set_description(cast(group), description) }
        for row in rows { adw_preferences_group_add(cast(group), row) }
        return group
    }

    /// A row that reads text; summary rows are titled so screen readers read them.
    private func row(_ title: String, subtitle: String? = nil, suffix: Widget? = nil) -> Widget {
        let row = adw_action_row_new()!
        adw_preferences_row_set_title(cast(row), title)
        if let subtitle { adw_action_row_set_subtitle(cast(row), subtitle) }
        if let suffix { adw_action_row_add_suffix(cast(row), suffix) }
        return row
    }

    /// Runs `apply` with the preference's value now and after every change, while the window is open.
    private func bind<Value>(_ bridge: ObservationBridge, _ read: @escaping (PlaybackPreferences) -> Value,
                             _ apply: @escaping (Value) -> Void) {
        bridge.bind({ [weak self] in self.map { read($0.preferences) } }) { [weak self] value in
            guard self != nil, let value else { return }
            apply(value)
        }
    }

    private func toggle(_ title: String, _ bridge: ObservationBridge,
                        _ key: ReferenceWritableKeyPath<PlaybackPreferences, Bool>) -> Widget {
        let row = adw_switch_row_new()!
        adw_preferences_row_set_title(cast(row), title)
        bind(bridge, { $0[keyPath: key] }) { active in
            if (adw_switch_row_get_active(cast(row)) != 0) != active { adw_switch_row_set_active(cast(row), active ? 1 : 0) }
        }
        onPointerSignal(raw(row), "notify::active") { [weak self] _ in
            guard let preferences = self?.preferences else { return }
            let active = adw_switch_row_get_active(cast(row)) != 0
            if preferences[keyPath: key] != active { preferences[keyPath: key] = active }
        }
        return row
    }

    private func combo<Value: Equatable>(_ title: String, _ choice: SettingsChoice<Value>, _ bridge: ObservationBridge,
                                         _ key: ReferenceWritableKeyPath<PlaybackPreferences, Value>) -> Widget {
        let row = adw_combo_row_new()!
        adw_preferences_row_set_title(cast(row), title)
        var strings = choice.titles.map { UnsafePointer(strdup($0)) } + [nil]
        let model = gtk_string_list_new(&strings)
        strings.forEach { free(UnsafeMutablePointer(mutating: $0)) }
        adw_combo_row_set_model(cast(row), model)
        g_object_unref(gpointer(model))
        bind(bridge, { $0[keyPath: key] }) { value in
            let index = choice.index(of: value)
            if adw_combo_row_get_selected(cast(row)) != index { adw_combo_row_set_selected(cast(row), index) }
        }
        onPointerSignal(raw(row), "notify::selected") { [weak self] _ in
            guard let preferences = self?.preferences, let value = choice.value(at: adw_combo_row_get_selected(cast(row))) else { return }
            if preferences[keyPath: key] != value { preferences[keyPath: key] = value }
        }
        return row
    }
}
