import AppKit
import SwiftUI
import PlayerCore

enum NextFileBehavior: String, CaseIterable {
    case ask, always, history, never

    var title: String {
        switch self {
        case .ask: return "Ask every time"
        case .always: return "Always load next"
        case .history: return "Return to history"
        case .never: return "Never load next"
        }
    }
}

final class PlayerPreferences: ObservableObject {
    static let builtInSkins = PlayerTheme.builtIns.map(\.id)
    static func defaultAccent(for skin: String) -> String {
        switch skin {
        case "Graphite": return "B9A7E8"
        case "Paper": return "DDA76B"
        default: return AppIcon.defaultAccent
        }
    }
    static let shared = PlayerPreferences()
    private let defaults: UserDefaults
    private let appliesToApplication: Bool
    var pictureInPicturePlacement: PictureInPicturePlacement? {
        get {
            guard let data = defaults.data(forKey: "pictureInPicturePlacement"),
                  let value = try? JSONDecoder().decode(PictureInPicturePlacement.self, from: data), value.isValid else { return nil }
            return value
        }
        set { defaults.set(newValue.flatMap { try? JSONEncoder().encode($0) }, forKey: "pictureInPicturePlacement") }
    }
    private var systemAppearanceObservation: NSKeyValueObservation?
    private var appliedIconPalette: ThemePalette?
    @Published private(set) var systemIsDark = true
    @Published var controllerHeight: Double { didSet { save() } }
    @Published var controllerOptions = ControllerLayoutOptions() {
        didSet { if let data = try? JSONEncoder().encode(controllerOptions) { defaults.set(data, forKey: "controllerLayout") } }
    }
    @Published var skin: String {
        didSet {
            if skin != oldValue {
                backgroundOverrides = [:]
                accentOverrides = [:]
            }
            save()
        }
    }
    @Published private(set) var customThemes: [PlayerTheme] {
        didSet { if let data = try? JSONEncoder().encode(customThemes) { defaults.set(data, forKey: "themes") }; save() }
    }
    @Published var appearance: String { didSet { save() } }
    @Published var previousNext: Bool { didSet { save() } }
    @Published var accentOverrides: [String: String] { didSet { save() } }
    @Published var backgroundOverrides: [String: String] { didSet { save() } }

    @Published var rememberVolume: Bool { didSet { savePlayback() } }
    @Published var rememberTrackChoices: Bool { didSet { savePlayback() } }
    @Published var trackPreferences: TrackPreferences {
        didSet {
            if let data = try? JSONEncoder().encode(trackPreferences) { defaults.set(data, forKey: "trackPreferences") }
        }
    }
    @Published var storedVolume: Double { didSet { savePlayback() } }
    @Published var unmutedVolume: Double { didSet { savePlayback() } }
    @Published var nextFileBehavior: NextFileBehavior { didSet { savePlayback() } }
    @Published var timelinePreviews: Bool { didSet { savePlayback() } }
    @Published var onlineHistoryThumbnails: Bool { didSet { savePlayback() } }
    // TVmaze. Every lookup is opt-in; nothing leaves the Mac until one of these is on.
    @Published var tvmazeHighResolutionPosters: Bool { didSet { saveTVmaze() } }
    @Published var tvmazeEpisodeDetails: Bool { didSet { saveTVmaze() } }
    @Published var tvmazeEpisodeStills: Bool { didSet { saveTVmaze() } }
    @Published var tvmazeSeasonProgress: Bool { didSet { saveTVmaze() } }
    @Published var tvmazeMissingEpisodes: Bool { didSet { saveTVmaze() } }
    @Published var tvmazeSeriesDetails: Bool { didSet { saveTVmaze() } }
    @Published var tvmazeCast: Bool { didSet { saveTVmaze() } }
    @Published var tvmazeEpisodeOrder: Bool { didSet { saveTVmaze() } }
    @Published var tvmazeSubtitleSearch: Bool { didSet { saveTVmaze() } }
    @Published var tvmazeAlternateTitles: Bool { didSet { saveTVmaze() } }
    /// Bumped when a series choice changes so open cards look again.
    @Published private(set) var tvmazeMatchRevision = 0
    func tvmazeMatchesChanged() { tvmazeMatchRevision += 1 }
    var tvmazeOptions: TVmazeOptions {
        TVmazeOptions(highResolutionPosters: tvmazeHighResolutionPosters, matchAliases: tvmazeAlternateTitles)
    }
    /// True when any feature needs the series TVmaze matched to a file.
    var tvmazeLookupsEnabled: Bool {
        onlineHistoryThumbnails || tvmazeEpisodeDetails || tvmazeEpisodeStills || tvmazeSeasonProgress || tvmazeMissingEpisodes
            || tvmazeSeriesDetails || tvmazeEpisodeOrder || tvmazeSubtitleSearch
    }
    /// True when a history card needs the series' episode list.
    var tvmazeNeedsEpisodes: Bool { tvmazeEpisodeDetails || tvmazeSeasonProgress || tvmazeMissingEpisodes }
    @Published var videoRenderingQuality: VideoRenderingQuality { didSet { savePlayback() } }
    @Published var autoSkipIntros: Bool { didSet { savePlayback() } }
    @Published var autoSkipOutros: Bool { didSet { savePlayback() } }
    @Published var fingerprintStorageMB: Int {
        didSet {
            savePlayback()
            if appliesToApplication {
                IntroCacheStorage.maximumBytes = fingerprintStorageMB * 1_000_000
                refreshFingerprintStorage(enforceLimit: true)
            }
        }
    }
    @Published private(set) var fingerprintStorageBytes = 0
    @Published private(set) var updatingFingerprintStorage = false
    static let fingerprintStorageOptions = [0, 25, 50, 100, 250, 500, 1000]
    static let episodeCacheDirectory = CommandLine.arguments.contains("--smoke-test")
        ? FileManager.default.temporaryDirectory.appendingPathComponent("player-segments-smoke-\(ProcessInfo.processInfo.processIdentifier)")
        : IntroCacheStorage.defaultDirectory
    private static let cacheQueue = DispatchQueue(label: "player.fingerprint-cache-maintenance", qos: .utility)
    @Published var subtitleFont: String { didSet { savePlayback() } }
    @Published var subtitleSize: Double { didSet { savePlayback() } }
    @Published var subtitleOutline: Double { didSet { savePlayback() } }
    @Published var subtitleBackground: Double { didSet { savePlayback() } }
    @Published var subtitlePosition: Double { didSet { savePlayback() } }
    @Published var overrideASS: Bool { didSet { savePlayback() } }
    @Published var finderTags: Bool { didSet { saveFinder() } }
    @Published var finderComments: Bool { didSet { saveFinder() } }
    @Published var finderTagColor: FinderTagColor { didSet { saveFinder() } }

    init(defaults: UserDefaults? = nil) {
        appliesToApplication = defaults == nil
        // UI smoke tests never change the user's preferences.
        self.defaults = defaults ?? (CommandLine.arguments.contains("--smoke-test")
            ? UserDefaults(suiteName: "com.406labs.player.smoke-preferences")! : .standard)
        if defaults == nil && CommandLine.arguments.contains("--smoke-test") {
            self.defaults.removePersistentDomain(forName: "com.406labs.player.smoke-preferences")
        }
        let finder = self.defaults.dictionary(forKey: "finderPreferences") ?? [:]
        finderTags = finder["tags"] as? Bool ?? true
        finderComments = finder["comments"] as? Bool ?? true
        finderTagColor = (finder["tagColor"] as? Int).flatMap(FinderTagColor.init(rawValue:)) ?? .blue
        let playback = self.defaults.dictionary(forKey: "playbackPreferences") ?? [:]
        rememberVolume = playback["rememberVolume"] as? Bool ?? true
        rememberTrackChoices = playback["rememberTrackChoices"] as? Bool ?? true
        trackPreferences = self.defaults.data(forKey: "trackPreferences")
            .flatMap { try? JSONDecoder().decode(TrackPreferences.self, from: $0) } ?? TrackPreferences()
        storedVolume = min(100, max(0, playback["volume"] as? Double ?? 80))
        unmutedVolume = min(100, max(1, playback["unmutedVolume"] as? Double ?? 80))
        // Ask for consent on upgrade as well as on a fresh install.
        nextFileBehavior = (playback["nextFileBehavior"] as? String).flatMap(NextFileBehavior.init(rawValue:)) ?? .ask
        timelinePreviews = playback["timelinePreviews"] as? Bool ?? true
        onlineHistoryThumbnails = playback["onlineHistoryThumbnails"] as? Bool ?? false
        let tvmaze = self.defaults.dictionary(forKey: "tvmazePreferences") ?? [:]
        tvmazeHighResolutionPosters = tvmaze["highResolutionPosters"] as? Bool ?? false
        tvmazeEpisodeDetails = tvmaze["episodeDetails"] as? Bool ?? false
        tvmazeEpisodeStills = tvmaze["episodeStills"] as? Bool ?? false
        tvmazeSeasonProgress = tvmaze["seasonProgress"] as? Bool ?? false
        tvmazeMissingEpisodes = tvmaze["missingEpisodes"] as? Bool ?? false
        tvmazeSeriesDetails = tvmaze["seriesDetails"] as? Bool ?? false
        tvmazeCast = tvmaze["cast"] as? Bool ?? false
        tvmazeEpisodeOrder = tvmaze["episodeOrder"] as? Bool ?? false
        tvmazeSubtitleSearch = tvmaze["subtitleSearch"] as? Bool ?? false
        tvmazeAlternateTitles = tvmaze["alternateTitles"] as? Bool ?? false
        videoRenderingQuality = (playback["videoRenderingQuality"] as? String)
            .flatMap(VideoRenderingQuality.init(rawValue:)) ?? .efficient
        autoSkipIntros = playback["autoSkipIntros"] as? Bool ?? false
        autoSkipOutros = playback["autoSkipOutros"] as? Bool ?? false
        let storageMB = playback["fingerprintStorageMB"] as? Int ?? 100
        fingerprintStorageMB = Self.fingerprintStorageOptions.contains(storageMB) ? storageMB : 100
        subtitleFont = playback["subtitleFont"] as? String ?? "sans-serif"
        subtitleSize = min(80, max(16, playback["subtitleSize"] as? Double ?? 40))
        subtitleOutline = min(6, max(0, playback["subtitleOutline"] as? Double ?? 2))
        subtitleBackground = min(1, max(0, playback["subtitleBackground"] as? Double ?? 0))
        subtitlePosition = min(100, max(0, playback["subtitlePosition"] as? Double ?? 100))
        overrideASS = playback["overrideASS"] as? Bool ?? false
        let stored = self.defaults.dictionary(forKey: "appearancePreferences") ?? [:]
        controllerHeight = min(140, max(48, stored["height"] as? Double ?? 48))
        let migrated = stored["themeVersion"] as? Int == 3
        let legacy = (self.defaults.data(forKey: "customSkins").flatMap { try? JSONDecoder().decode([LegacySkin].self, from: $0) } ?? [])
        let loadedThemes = (migrated
            ? (self.defaults.data(forKey: "themes").flatMap { try? JSONDecoder().decode([PlayerTheme].self, from: $0) } ?? [])
            : legacy.map(\.theme)).filter { $0.id.hasPrefix("custom:") && $0.isValid }
        customThemes = loadedThemes
        let savedSkin = stored["skin"] as? String ?? "Mineral"
        skin = Self.builtInSkins.contains(savedSkin) || loadedThemes.contains(where: { $0.id == savedSkin }) ? savedSkin : "Mineral"
        appearance = ["Dark", "Light", "System"].contains(stored["appearance"] as? String ?? "") ? stored["appearance"] as! String : "Dark"
        previousNext = stored["previousNext"] as? Bool ?? true
        controllerOptions = (self.defaults.data(forKey: "controllerLayout")
            .flatMap { try? JSONDecoder().decode(ControllerLayoutOptions.self, from: $0) } ?? .init()).normalized()
        accentOverrides = (stored["accents"] as? [String: String] ?? [:]).filter { ThemePalette.isHex($0.value) }
        backgroundOverrides = (stored["backgrounds"] as? [String: String] ?? [:]).filter { ThemePalette.isHex($0.value) }
        systemIsDark = NSApp?.effectiveAppearance.bestMatch(from: [.aqua, .darkAqua]) == .darkAqua
        if !migrated {
            if let old = legacy.first(where: { $0.id == skin }), old.appearance == nil {
                appearance = ThemePalette(accent: old.accent, background: old.background).isDark ? "Dark" : "Light"
            }
            var active = selectedTheme
            // A legacy custom skin showed the same background in either mode.
            if let old = legacy.first(where: { $0.id == skin }), active.isValid {
                active.setPalette(.init(accent: old.accent, background: old.background), for: resolvedMode)
            }
            let originalAccent = legacy.first(where: { $0.id == skin })?.accent ?? Self.defaultAccent(for: skin)
            if let oldAccent = stored["accent"] as? String, ThemePalette.isHex(oldAccent), oldAccent != originalAccent,
               !(oldAccent == "F5A664" && stored["paletteVersion"] == nil) {
                active.light.accent = oldAccent; active.dark.accent = oldAccent
            }
            for (mode, background) in backgroundOverrides {
                var palette = active.palette(for: mode); palette.background = background
                active.setPalette(palette, for: mode)
            }
            if active != selectedTheme {
                // Keep the saved original and capture pending customizations as a new theme.
                var name = "\(active.name) Custom", suffix = 2
                while allThemes.contains(where: { $0.name.caseInsensitiveCompare(name) == .orderedSame }) {
                    name = "\(active.name) Custom \(suffix)"; suffix += 1
                }
                let preserved = PlayerTheme(id: "custom:" + UUID().uuidString, name: name, light: active.light, dark: active.dark)
                customThemes.append(preserved); skin = preserved.id
            }
            backgroundOverrides = [:]; accentOverrides = [:]
        }
        if let data = try? JSONEncoder().encode(customThemes) { self.defaults.set(data, forKey: "themes") }
        save()
        if appliesToApplication {
            IntroCacheStorage.maximumBytes = fingerprintStorageMB * 1_000_000
            refreshFingerprintStorage(enforceLimit: true)
            systemAppearanceObservation = NSApp?.observe(\.effectiveAppearance, options: [.new]) { [weak self] app, _ in
                DispatchQueue.main.async { self?.updateSystemAppearance(app.effectiveAppearance.bestMatch(from: [.aqua, .darkAqua]) == .darkAqua) }
            }
        }
    }
    var resolvedMode: String { appearance == "System" ? (systemIsDark ? "Dark" : "Light") : appearance }
    var allThemes: [PlayerTheme] { PlayerTheme.builtIns + customThemes }
    var selectedTheme: PlayerTheme { allThemes.first { $0.id == skin } ?? PlayerTheme.builtIns[0] }
    var currentPalette: ThemePalette {
        var palette = selectedTheme.palette(for: resolvedMode)
        if let accent = accentOverrides[resolvedMode] { palette.accent = accent }
        if let background = backgroundOverrides[resolvedMode] { palette.background = background }
        return palette
    }
    var colorScheme: ColorScheme { currentPalette.colorScheme }
    var nativeAppearance: NSAppearance? { NSAppearance(named: colorScheme == .light ? .aqua : .darkAqua) }
    var accentHex: String {
        get { currentPalette.accent }
        set { if ThemePalette.isHex(newValue) { accentOverrides[resolvedMode] = newValue } }
    }
    var accentColor: Color { currentPalette.accentColor }
    var accentForeground: Color { currentPalette.accentForeground }
    var surface: Color { currentPalette.surface }
    var canvas: Color { surface }
    func setBackground(_ color: Color) {
        if let value = ThemePalette.hex(color) { backgroundOverrides[resolvedMode] = value }
    }
    func setAccent(_ color: Color) {
        if let value = ThemePalette.hex(color) { accentHex = value }
    }
    func resetAccent() { accentOverrides[resolvedMode] = nil }
    func resetBackground() { backgroundOverrides[resolvedMode] = nil }

    func updateSystemAppearance(_ dark: Bool) {
        guard systemIsDark != dark else { return }
        systemIsDark = dark
        if appearance == "System" { applyAppearance() }
    }
    func themeNameError(_ name: String, excluding id: String? = nil) -> String? {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        if trimmed.isEmpty { return "Enter a name for this theme." }
        if trimmed.count > 60 { return "Use a name with 60 characters or fewer." }
        if allThemes.contains(where: { $0.id != id && $0.name.caseInsensitiveCompare(trimmed) == .orderedSame }) {
            return "A theme with this name already exists."
        }
        return nil
    }
    func draftTheme(copy: Bool = false) -> PlayerTheme {
        var theme = selectedTheme
        for mode in ["Light", "Dark"] {
            var palette = theme.palette(for: mode)
            if let accent = accentOverrides[mode] { palette.accent = accent }
            if let background = backgroundOverrides[mode] { palette.background = background }
            theme.setPalette(palette, for: mode)
        }
        if theme.isBuiltIn || copy {
            let base = theme.name + " Copy"
            var name = base, suffix = 2
            while themeNameError(name) != nil { name = "\(base) \(suffix)"; suffix += 1 }
            theme = PlayerTheme(id: "custom:" + UUID().uuidString, name: name, light: theme.light, dark: theme.dark)
        }
        return theme
    }
    @discardableResult func saveTheme(_ draft: PlayerTheme) -> Bool {
        guard !draft.isBuiltIn, draft.isValid, themeNameError(draft.name, excluding: draft.id) == nil else { return false }
        var theme = draft
        theme.name = theme.name.trimmingCharacters(in: .whitespacesAndNewlines)
        if let index = customThemes.firstIndex(where: { $0.id == theme.id }) { customThemes[index] = theme }
        else { customThemes.append(theme) }
        skin = theme.id
        accentOverrides = [:]; backgroundOverrides = [:]
        save()
        return true
    }
    func deleteTheme(id: String) {
        guard customThemes.contains(where: { $0.id == id }) else { return }
        if skin == id { skin = "Mineral" }
        customThemes.removeAll { $0.id == id }
    }
    var minimumControllerHeight: Double { ceil(controllerOptions.minimumHeight / 4) * 4 }
    var displayedControllerHeight: Double { max(controllerHeight, minimumControllerHeight) }
    func resetController() { controllerOptions = .init(); controllerHeight = 48; previousNext = true }
    func resetTheme() { skin = "Mineral"; appearance = "Dark"; accentOverrides = [:]; backgroundOverrides = [:] }
    func updateAppIcon() {
        let palette = currentPalette
        guard appliesToApplication, appliedIconPalette != palette else { return }
        appliedIconPalette = palette
        NSApp?.applicationIconImage = AppIcon.image(accent: NSColor(palette.accentColor), background: NSColor(palette.surface))
    }
    private func applyAppearance() {
        guard appliesToApplication else { return }
        updateAppIcon()
        for window in NSApp?.windows ?? [] {
            // Native color panels and alerts retain their own presentation.
            guard window is PlayerWindow || window is SettingsWindow else { continue }
            window.appearance = nativeAppearance
            window.backgroundColor = NSColor(surface)
        }
    }
    private func save() {
        defaults.set(["themeVersion": 3, "height": controllerHeight, "skin": skin, "appearance": appearance,
                      "previousNext": previousNext, "accents": accentOverrides, "backgrounds": backgroundOverrides], forKey: "appearancePreferences")
        applyAppearance()
    }
    private func savePlayback() {
        defaults.set(["rememberVolume": rememberVolume, "volume": storedVolume, "unmutedVolume": unmutedVolume,
                      "rememberTrackChoices": rememberTrackChoices,
                      "nextFileBehavior": nextFileBehavior.rawValue, "timelinePreviews": timelinePreviews,
                      "onlineHistoryThumbnails": onlineHistoryThumbnails,
                      "videoRenderingQuality": videoRenderingQuality.rawValue,
                      "autoSkipIntros": autoSkipIntros, "autoSkipOutros": autoSkipOutros, "fingerprintStorageMB": fingerprintStorageMB,
                      "subtitleFont": subtitleFont, "subtitleSize": subtitleSize, "subtitleOutline": subtitleOutline,
                      "subtitleBackground": subtitleBackground, "subtitlePosition": subtitlePosition,
                      "overrideASS": overrideASS], forKey: "playbackPreferences")
    }
    private func saveTVmaze() {
        defaults.set(["highResolutionPosters": tvmazeHighResolutionPosters, "episodeDetails": tvmazeEpisodeDetails,
                      "episodeStills": tvmazeEpisodeStills, "seasonProgress": tvmazeSeasonProgress,
                      "missingEpisodes": tvmazeMissingEpisodes, "seriesDetails": tvmazeSeriesDetails, "cast": tvmazeCast,
                      "episodeOrder": tvmazeEpisodeOrder, "subtitleSearch": tvmazeSubtitleSearch,
                      "alternateTitles": tvmazeAlternateTitles], forKey: "tvmazePreferences")
    }
    func resetTVmaze() {
        onlineHistoryThumbnails = false
        tvmazeHighResolutionPosters = false; tvmazeEpisodeDetails = false; tvmazeEpisodeStills = false
        tvmazeSeasonProgress = false; tvmazeMissingEpisodes = false; tvmazeSeriesDetails = false; tvmazeCast = false
        tvmazeEpisodeOrder = false; tvmazeSubtitleSearch = false; tvmazeAlternateTitles = false
    }
    private func saveFinder() {
        defaults.set(["tags": finderTags, "comments": finderComments, "tagColor": finderTagColor.rawValue], forKey: "finderPreferences")
    }
    func resetPlayback() {
        rememberVolume = true; storedVolume = 80; unmutedVolume = 80; nextFileBehavior = .ask; timelinePreviews = true
        rememberTrackChoices = true; trackPreferences = TrackPreferences()
        videoRenderingQuality = .efficient
        autoSkipIntros = false; autoSkipOutros = false; fingerprintStorageMB = 100
    }
    func refreshFingerprintStorage(enforceLimit: Bool = false, clear: Bool = false) {
        updatingFingerprintStorage = true
        Self.cacheQueue.async { [weak self] in
            let storage = IntroCacheStorage(directory: Self.episodeCacheDirectory)
            if clear { storage.clear() }
            if enforceLimit { storage.enforceLimit() }
            let bytes = storage.usageBytes
            DispatchQueue.main.async {
                self?.fingerprintStorageBytes = bytes
                self?.updatingFingerprintStorage = false
            }
        }
    }
    func resetSubtitles() {
        subtitleFont = "sans-serif"; subtitleSize = 40; subtitleOutline = 2; subtitleBackground = 0; subtitlePosition = 100; overrideASS = false
    }
    func reset() {
        resetController(); resetTheme()
    }
}


struct PreferencesView: View {
    static let windowSize = NSSize(width: 720, height: 780)
    private var tab: State<String>
    private var integration: State<String>
    private var appearancePage: State<String>
    init(tab: String = "appearance", integration: String = "finder", appearancePage: String = "themes") {
        self.tab = State(initialValue: tab)
        self.integration = State(initialValue: integration)
        self.appearancePage = State(initialValue: appearancePage)
    }
    @ObservedObject var preferences = PlayerPreferences.shared
    var body: some View {
        VStack(spacing: 0) {
            Picker("Settings category", selection: tab.projectedValue) {
                Text("Appearance").tag("appearance")
                Text("Playback").tag("playback")
                Text("Subtitles").tag("subtitles")
                Text("Integrations").tag("integrations")
            }
            .pickerStyle(.segmented).labelsHidden().controlSize(.large)
            .padding(.horizontal, 20).padding(.vertical, 14)
            Divider()
            if tab.wrappedValue == "appearance" {
                AppearancePreferencesView(page: appearancePage.wrappedValue).frame(maxHeight: .infinity, alignment: .top)
            } else if tab.wrappedValue == "playback" {
            ScrollView {
            VStack(alignment: .leading, spacing: 20) {
                Text("Playback").font(.title2.weight(.semibold))
                SettingsSection(title: "Video rendering") {
                    VStack(alignment: .leading, spacing: 10) {
                        Picker("Rendering quality", selection: $preferences.videoRenderingQuality) {
                            ForEach(VideoRenderingQuality.allCases, id: \.self) { Text($0.title).tag($0) }
                        }
                        Text(preferences.videoRenderingQuality.detail)
                            .font(.body).foregroundStyle(.secondary)
                        Text("Applies immediately, including during playback.")
                            .font(.caption).foregroundStyle(.secondary)
                    }.frame(maxWidth: .infinity, alignment: .leading)
                }
                SettingsSection(title: "Playback behavior") {
                    VStack(alignment: .leading, spacing: 16) {
                        Toggle("Remember volume between launches", isOn: $preferences.rememberVolume)
                        Divider()
                        VStack(alignment: .leading, spacing: 10) {
                            Text("Playing the next file").font(.headline)
                            Text("Choose what happens when playback finishes. The next file comes from the same folder and resumes from its saved position. Playback stops at the end of the folder.")
                                .font(.body).foregroundStyle(.secondary)
                            Picker("When a file finishes", selection: $preferences.nextFileBehavior) {
                                ForEach(NextFileBehavior.allCases, id: \.self) { Text($0.title).tag($0) }
                            }
                        }
                        Divider()
                        Toggle("Show timeline thumbnails on hover", isOn: $preferences.timelinePreviews)
                    }.frame(maxWidth: .infinity, alignment: .leading)
                }
                SettingsSection(title: "Audio and subtitle choices") {
                    VStack(alignment: .leading, spacing: 12) {
                        Toggle("Remember choices for new files", isOn: $preferences.rememberTrackChoices)
                        Text("Choosing an audio or subtitle track remembers its language and type for other files, including the next episode. Subtitles Off is remembered too. Each file’s saved choices take priority; files without a matching track use their defaults.")
                            .font(.body).foregroundStyle(.secondary)
                        Text("Audio: \(preferences.trackPreferences.audio?.summary ?? "File default")")
                        Text("Subtitles: \(preferences.trackPreferences.subtitlesOff ? "Off" : preferences.trackPreferences.subtitles?.summary ?? "File default")")
                        Text("Tracks without a language tag cannot be matched across files.")
                            .font(.caption).foregroundStyle(.secondary)
                        Button("Clear remembered choices") { preferences.trackPreferences = TrackPreferences() }
                            .disabled(preferences.trackPreferences.isEmpty)
                    }.frame(maxWidth: .infinity, alignment: .leading)
                }
                EpisodePreferencesView()
                settingsHint("Customize playback controls in [Appearance → Controller](player-settings://controller).") {
                    appearancePage.wrappedValue = "controller"
                    tab.wrappedValue = "appearance"
                }
                Button("Restore playback defaults") { preferences.resetPlayback() }
            }.padding(20)
            }
            } else if tab.wrappedValue == "integrations" {
                Picker("Integration", selection: integration.projectedValue) {
                    Text("Finder").tag("finder")
                    Text("OpenSubtitles").tag("opensubtitles")
                    Text("TVmaze").tag("tvmaze")
                }.labelsHidden().pickerStyle(.segmented).padding(.horizontal, 20).padding(.top, 14)
                ScrollView {
                if integration.wrappedValue == "opensubtitles" {
                    VStack(alignment: .leading, spacing: 16) {
                        OpenSubtitlesSettingsView()
                        settingsHint("Change how subtitles look in [Subtitles settings](player-settings://subtitles).") {
                            tab.wrappedValue = "subtitles"
                        }
                    }.padding(20)
                } else if integration.wrappedValue == "tvmaze" {
                    TVmazeSettingsView(preferences: preferences).padding(20)
                } else {
                VStack(alignment: .leading, spacing: 20) {
                    Text("Finder").font(.title2.weight(.semibold))
                    SettingsSection(title: "File metadata") {
                        VStack(alignment: .leading, spacing: 18) {
                            VStack(alignment: .leading, spacing: 6) {
                                Toggle("Tag the last file played in each folder", isOn: $preferences.finderTags)
                                Text("Moves the last-seen tag to the file you open, keeping your other tags.")
                                    .font(.body).foregroundStyle(.secondary)
                                Picker("Tag color", selection: $preferences.finderTagColor) {
                                    ForEach(FinderTagColor.allCases, id: \.self) { color in
                                        Text(color.title).tag(color)
                                    }
                                }.disabled(!preferences.finderTags)
                                Text("Applies to the current file and files you open next.")
                                    .font(.body).foregroundStyle(.secondary)
                            }
                            Divider()
                            VStack(alignment: .leading, spacing: 6) {
                                Toggle("Save watch progress in Finder comments", isOn: $preferences.finderComments)
                                Text("Adds the watched percentage to the file’s comment, keeping your other notes.")
                                    .font(.body).foregroundStyle(.secondary)
                                VStack(alignment: .leading, spacing: 8) {
                                    Text("Requires permission to control Finder.")
                                        .font(.body).foregroundStyle(.secondary)
                                    Link("Open Automation Settings…", destination: URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_Automation")!)
                                        .buttonStyle(.plain)
                                        .foregroundStyle(preferences.accentColor)
                                }.padding(.top, 6)
                            }
                        }.frame(maxWidth: .infinity, alignment: .leading)
                    }
                    Text("Turning these off leaves existing tags and comments in place. Player still remembers your playback position and subtitle timing.")
                        .font(.body).foregroundStyle(.secondary)
                }.padding(20)
                }
                }.frame(maxHeight: .infinity, alignment: .top)
            } else {
            ScrollView {
            VStack(alignment: .leading, spacing: 16) {
              Text("Subtitles").font(.title2.weight(.semibold))
              SettingsSection(title: "Subtitle appearance") {
                HStack {
                    Text("Font").frame(width: 145, alignment: .leading)
                    TextField("Font family", text: $preferences.subtitleFont)
                }
                settingSlider("Font size", value: $preferences.subtitleSize, range: 16...80, suffix: "pt")
                settingSlider("Outline", value: $preferences.subtitleOutline, range: 0...6, suffix: "pt")
                settingSlider("Background opacity", value: $preferences.subtitleBackground, range: 0...1, suffix: "%", scale: 100)
                settingSlider("Vertical position", value: $preferences.subtitlePosition, range: 0...100, suffix: "%")
                Text("0% is the top; 100% is the bottom.").font(.body).foregroundStyle(.secondary)
                Toggle("Override ASS/SSA file styling", isOn: $preferences.overrideASS)
                Text("Styled subtitles keep their original appearance unless overridden. Image subtitles cannot be restyled.")
                    .font(.body).foregroundStyle(.secondary)
              }
                settingsHint("Set up subtitle downloads in [OpenSubtitles settings](player-settings://opensubtitles).") {
                    integration.wrappedValue = "opensubtitles"
                    tab.wrappedValue = "integrations"
                }
                Button("Restore subtitle defaults") { preferences.resetSubtitles() }
            }.padding(20)
            }
            }
            Spacer(minLength: 0)
        }
        .font(.system(size: 13))
        .groupBoxStyle(SettingsGroupBoxStyle())
        .frame(minWidth: 680, minHeight: 520, maxHeight: .infinity, alignment: .top)
        .background(preferences.surface).tint(preferences.accentColor).preferredColorScheme(preferences.colorScheme)
    }
    private func settingsHint(_ text: LocalizedStringKey, action: @escaping () -> Void) -> some View {
        Text(text).font(.body).foregroundStyle(.secondary)
            .environment(\.openURL, OpenURLAction { _ in action(); return .handled })
    }
    private func settingSlider(_ title: String, value: Binding<Double>, range: ClosedRange<Double>, suffix: String, scale: Double = 1) -> some View {
        HStack {
            Text(title).frame(width: 145, alignment: .leading)
            PlayerSlider(value: value, range: range, accent: preferences.accentColor, label: title).frame(height: 20)
            Text("\(Int((value.wrappedValue * scale).rounded())) \(suffix)").monospacedDigit().frame(width: 55, alignment: .trailing)
        }
    }
}
