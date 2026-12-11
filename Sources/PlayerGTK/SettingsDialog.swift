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
    static let appearance = SettingsChoice(AppearanceMode.allCases) { $0.title }
    static let quality = SettingsChoice(VideoRenderingQuality.allCases) { $0.title }
    static let nextFile = SettingsChoice(NextFileBehavior.allCases) { $0.title }
    static let storageLimit = SettingsChoice(PlaybackPreferences.fingerprintStorageOptions) { $0 == 0 ? "Don't save" : "\($0) MB" }

    static let qualityCaption = "Applies immediately, including during playback."
    static func qualityDetail(_ quality: VideoRenderingQuality) -> String { quality.detail }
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

    static func colorScheme(_ mode: AppearanceMode) -> AdwColorScheme {
        switch mode {
        case .system: return ADW_COLOR_SCHEME_DEFAULT
        case .light: return ADW_COLOR_SCHEME_FORCE_LIGHT
        case .dark: return ADW_COLOR_SCHEME_FORCE_DARK
        }
    }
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
    /// False until the store has been measured since the window opened.
    private var measured = false

    init(preferences: PlaybackPreferences, themes: ThemePreferences, storage: FingerprintStorage,
         onClosed: @escaping () -> Void) {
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
        let appearance = combo("Appearance", SettingsText.appearance, bridge, on: themes, \.appearance)
        return page("Appearance", icon: "preferences-desktop-appearance-symbolic", [group(nil, [appearance])])
    }

    private func playbackPage(_ bridge: ObservationBridge) -> Widget {
        let quality = combo("Rendering quality", SettingsText.quality, bridge, \.videoRenderingQuality)
        bind(bridge, { $0.videoRenderingQuality }) { adw_action_row_set_subtitle(cast(quality), SettingsText.qualityDetail($0)) }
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
        combo(title, choice, bridge, on: preferences, key)
    }

    private func combo<Root: AnyObject, Value: Equatable>(_ title: String, _ choice: SettingsChoice<Value>, _ bridge: ObservationBridge,
                                                          on root: Root, _ key: ReferenceWritableKeyPath<Root, Value>) -> Widget {
        let row = adw_combo_row_new()!
        adw_preferences_row_set_title(cast(row), title)
        var strings = choice.titles.map { UnsafePointer(strdup($0)) } + [nil]
        let model = gtk_string_list_new(&strings)
        strings.forEach { free(UnsafeMutablePointer(mutating: $0)) }
        adw_combo_row_set_model(cast(row), model)
        g_object_unref(gpointer(model))
        bridge.bind({ [weak root] in root.map { $0[keyPath: key] } }) { [weak self] value in
            guard self != nil, let value else { return }
            let index = choice.index(of: value)
            if adw_combo_row_get_selected(cast(row)) != index { adw_combo_row_set_selected(cast(row), index) }
        }
        onPointerSignal(raw(row), "notify::selected") { [weak root] _ in
            guard let root, let value = choice.value(at: adw_combo_row_get_selected(cast(row))) else { return }
            if root[keyPath: key] != value { root[keyPath: key] = value }
        }
        return row
    }
}
