import AppKit
import SwiftUI
import PlayerCore

enum NextFileBehavior: String, CaseIterable {
    case ask, always, never

    var title: String {
        switch self {
        case .ask: return "Ask every time"
        case .always: return "Always load next"
        case .never: return "Never load next"
        }
    }
}

final class PlayerPreferences: ObservableObject {
    static let shared = PlayerPreferences()
    private let defaults: UserDefaults
    private var appliedIconAccent: String?
    @Published var controllerHeight: Double { didSet { save() } }
    @Published var skin: String { didSet { if skin != oldValue { backgroundOverrides = [:] }; save() } }
    @Published var appearance: String { didSet { save() } }
    @Published var previousNext: Bool { didSet { save() } }
    @Published var accentHex: String { didSet { save() } }
    @Published var backgroundOverrides: [String: String] { didSet { save() } }

    @Published var rememberVolume: Bool { didSet { savePlayback() } }
    @Published var storedVolume: Double { didSet { savePlayback() } }
    @Published var unmutedVolume: Double { didSet { savePlayback() } }
    @Published var nextFileBehavior: NextFileBehavior { didSet { savePlayback() } }
    @Published var timelinePreviews: Bool { didSet { savePlayback() } }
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
        // UI smoke tests never change the user's preferences.
        self.defaults = defaults ?? (CommandLine.arguments.contains("--smoke-test")
            ? UserDefaults(suiteName: "com.carlos.player.smoke-preferences")! : .standard)
        if defaults == nil && CommandLine.arguments.contains("--smoke-test") {
            self.defaults.removePersistentDomain(forName: "com.carlos.player.smoke-preferences")
        }
        let finder = self.defaults.dictionary(forKey: "finderPreferences") ?? [:]
        finderTags = finder["tags"] as? Bool ?? true
        finderComments = finder["comments"] as? Bool ?? true
        finderTagColor = (finder["tagColor"] as? Int).flatMap(FinderTagColor.init(rawValue:)) ?? .blue
        let playback = self.defaults.dictionary(forKey: "playbackPreferences") ?? [:]
        rememberVolume = playback["rememberVolume"] as? Bool ?? true
        storedVolume = min(100, max(0, playback["volume"] as? Double ?? 80))
        unmutedVolume = min(100, max(1, playback["unmutedVolume"] as? Double ?? 80))
        // Ask for consent on upgrade as well as on a fresh install.
        nextFileBehavior = (playback["nextFileBehavior"] as? String).flatMap(NextFileBehavior.init(rawValue:)) ?? .ask
        timelinePreviews = playback["timelinePreviews"] as? Bool ?? true
        subtitleFont = playback["subtitleFont"] as? String ?? "sans-serif"
        subtitleSize = min(80, max(16, playback["subtitleSize"] as? Double ?? 40))
        subtitleOutline = min(6, max(0, playback["subtitleOutline"] as? Double ?? 2))
        subtitleBackground = min(1, max(0, playback["subtitleBackground"] as? Double ?? 0))
        subtitlePosition = min(100, max(0, playback["subtitlePosition"] as? Double ?? 100))
        overrideASS = playback["overrideASS"] as? Bool ?? false
        var stored = self.defaults.dictionary(forKey: "appearancePreferences") ?? [:]
        controllerHeight = min(140, max(48, stored["height"] as? Double ?? 48))
        skin = ["Graphite", "Mineral", "Paper"].contains(stored["skin"] as? String ?? "") ? stored["skin"] as! String : "Mineral"
        appearance = ["Dark", "Light"].contains(stored["appearance"] as? String ?? "") ? stored["appearance"] as! String : "Dark"
        previousNext = stored["previousNext"] as? Bool ?? true
        let oldAccent = stored["accent"] as? String
        accentHex = oldAccent == nil || (oldAccent == "F5A664" && stored["paletteVersion"] == nil) ? AppIcon.defaultAccent : oldAccent!
        backgroundOverrides = stored["backgrounds"] as? [String: String] ?? [:]
        if stored["paletteVersion"] == nil {
            stored["paletteVersion"] = 2; stored["accent"] = accentHex
            self.defaults.set(stored, forKey: "appearancePreferences")
        }
    }
    var colorScheme: ColorScheme {
        if backgroundOverrides[appearance] != nil { return luminance(surface) > 0.179 ? .light : .dark }
        return appearance == "Light" ? .light : .dark
    }
    var nativeAppearance: NSAppearance? { NSAppearance(named: colorScheme == .light ? .aqua : .darkAqua) }
    var accentColor: Color {
        let value = UInt32(accentHex, radix: 16) ?? 0xA8D4E0
        return Color(red: Double((value >> 16) & 255) / 255, green: Double((value >> 8) & 255) / 255, blue: Double(value & 255) / 255)
    }
    private func luminance(_ color: Color) -> Double {
        let rgb = NSColor(color).usingColorSpace(.deviceRGB)!
        func linear(_ value: Double) -> Double { value <= 0.04045 ? value / 12.92 : pow((value + 0.055) / 1.055, 2.4) }
        return 0.2126 * linear(rgb.redComponent) + 0.7152 * linear(rgb.greenComponent) + 0.0722 * linear(rgb.blueComponent)
    }
    var accentForeground: Color { luminance(accentColor) > 0.179 ? .black : .white }
    private func hex(_ color: Color) -> String? {
        guard let rgb = NSColor(color).usingColorSpace(.deviceRGB) else { return nil }
        return String(format: "%02X%02X%02X", Int((rgb.redComponent * 255).rounded()), Int((rgb.greenComponent * 255).rounded()), Int((rgb.blueComponent * 255).rounded()))
    }
    func setBackground(_ color: Color) {
        if let value = hex(color) { backgroundOverrides[appearance] = value }
    }
    func resetBackground() { backgroundOverrides[appearance] = nil }
    func setAccent(_ color: Color) {
        if let value = hex(color) { accentHex = value }
    }
    var surface: Color {
        if let custom = backgroundOverrides[appearance], let value = UInt32(custom, radix: 16) { return color(value) }
        let light = appearance == "Light"
        switch skin {
        case "Mineral": return color(light ? 0xE9EEF0 : 0x152126)
        case "Paper": return color(light ? 0xEEECE7 : 0x25231F)
        default: return color(light ? 0xF0F1F3 : 0x17191C)
        }
    }
    var canvas: Color { surface }
    private func color(_ hex: UInt32) -> Color {
        Color(red: Double((hex >> 16) & 255) / 255, green: Double((hex >> 8) & 255) / 255, blue: Double(hex & 255) / 255)
    }
    func updateAppIcon() {
        guard appliedIconAccent != accentHex else { return }
        appliedIconAccent = accentHex
        let image = AppIcon.image(accent: NSColor(accentColor))
        NSApp?.applicationIconImage = image
    }
    private func save() {
        defaults.set(["paletteVersion": 2, "height": controllerHeight, "skin": skin, "appearance": appearance,
                      "previousNext": previousNext, "accent": accentHex, "backgrounds": backgroundOverrides], forKey: "appearancePreferences")
        updateAppIcon()
        for window in NSApp?.windows ?? [] {
            window.appearance = nativeAppearance
            window.backgroundColor = NSColor(surface)
        }
    }
    private func savePlayback() {
        defaults.set(["rememberVolume": rememberVolume, "volume": storedVolume, "unmutedVolume": unmutedVolume,
                      "nextFileBehavior": nextFileBehavior.rawValue, "timelinePreviews": timelinePreviews,
                      "subtitleFont": subtitleFont, "subtitleSize": subtitleSize, "subtitleOutline": subtitleOutline,
                      "subtitleBackground": subtitleBackground, "subtitlePosition": subtitlePosition,
                      "overrideASS": overrideASS], forKey: "playbackPreferences")
    }
    private func saveFinder() {
        defaults.set(["tags": finderTags, "comments": finderComments, "tagColor": finderTagColor.rawValue], forKey: "finderPreferences")
    }
    func resetPlayback() {
        rememberVolume = true; storedVolume = 80; unmutedVolume = 80; nextFileBehavior = .ask; timelinePreviews = true
    }
    func resetSubtitles() {
        subtitleFont = "sans-serif"; subtitleSize = 40; subtitleOutline = 2; subtitleBackground = 0; subtitlePosition = 100; overrideASS = false
    }
    func reset() {
        controllerHeight = 48; skin = "Mineral"; appearance = "Dark"; previousNext = true; accentHex = AppIcon.defaultAccent; backgroundOverrides = [:]
    }
}

private struct AppearancePreferencesView: View {
    @ObservedObject var preferences = PlayerPreferences.shared
    var body: some View {
        VStack(alignment: .leading, spacing: 20) {
            GroupBox("Rail layout") {
                VStack(alignment: .leading, spacing: 14) {
                    HStack {
                        Text("Controller height")
                        Slider(value: $preferences.controllerHeight, in: 48...140, step: 4)
                        Text("\(Int(preferences.controllerHeight)) pt").monospacedDigit().frame(width: 48)
                    }
                    Toggle("Show previous and next file buttons", isOn: $preferences.previousNext)
                }.padding(10).frame(maxWidth: .infinity, alignment: .leading)
            }
            GroupBox("Appearance") {
                VStack(alignment: .leading, spacing: 14) {
                    Picker("Skin", selection: $preferences.skin) {
                        ForEach(["Graphite", "Mineral", "Paper"], id: \.self) { Text($0) }
                    }
                    Picker("Appearance", selection: $preferences.appearance) {
                        Text("Dark").tag("Dark")
                        Text("Light").tag("Light")
                    }.pickerStyle(.segmented)
                    HStack {
                        ColorPicker("Background color", selection: Binding(get: { preferences.surface }, set: { preferences.setBackground($0) }), supportsOpacity: false)
                        Button("Use skin color") { preferences.resetBackground() }
                            .disabled(preferences.backgroundOverrides[preferences.appearance] == nil)
                    }
                    ColorPicker("Accent color", selection: Binding(get: { preferences.accentColor }, set: { preferences.setAccent($0) }), supportsOpacity: false)
                }.padding(10)
            }
            HStack {
                Text("Changes apply immediately.").font(.body).foregroundStyle(.secondary)
                Spacer()
                Button("Restore defaults") { preferences.reset() }
            }
        }
        .padding(20)
        .background(preferences.surface)
        .tint(preferences.accentColor).preferredColorScheme(preferences.colorScheme)
    }
}

struct PreferencesView: View {
    static let windowSize = NSSize(width: 540, height: 620)
    private var tab: State<String>
    private var integration: State<String>
    init(tab: String = "appearance", integration: String = "finder") {
        self.tab = State(initialValue: tab)
        self.integration = State(initialValue: integration)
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
                AppearancePreferencesView().frame(maxHeight: .infinity, alignment: .top)
            } else if tab.wrappedValue == "playback" {
            VStack(alignment: .leading, spacing: 20) {
                GroupBox("Playback") {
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
                    }.padding(12).frame(maxWidth: .infinity, alignment: .leading)
                }
                Text("Jump to Time, chapters, and frame stepping are in the Playback menu.")
                    .font(.callout).foregroundStyle(.secondary)
                Spacer()
                Button("Restore playback defaults") { preferences.resetPlayback() }
            }.padding(20)
            } else if tab.wrappedValue == "integrations" {
                Picker("Integration", selection: integration.projectedValue) {
                    Text("Finder").tag("finder")
                    Text("OpenSubtitles").tag("opensubtitles")
                }.pickerStyle(.segmented).padding(.horizontal, 20).padding(.top, 14)
                ScrollView {
                if integration.wrappedValue == "opensubtitles" {
                    OpenSubtitlesSettingsView().padding(20)
                } else {
                VStack(alignment: .leading, spacing: 20) {
                    GroupBox("Finder integration") {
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
                                }.padding(.top, 6)
                            }
                        }.padding(12).frame(maxWidth: .infinity, alignment: .leading)
                    }
                    Text("Turning these off leaves existing tags and comments in place. Player still remembers your playback position and subtitle timing.")
                        .font(.body).foregroundStyle(.secondary)
                }.padding(20)
                }
                }.frame(maxHeight: .infinity, alignment: .top)
            } else {
            VStack(alignment: .leading, spacing: 16) {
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
                Spacer()
                Button("Restore subtitle defaults") { preferences.resetSubtitles() }
            }.padding(20)
            }
        }
        .frame(width: Self.windowSize.width, height: Self.windowSize.height)
        .background(preferences.surface).tint(preferences.accentColor).preferredColorScheme(preferences.colorScheme)
    }
    private func settingSlider(_ title: String, value: Binding<Double>, range: ClosedRange<Double>, suffix: String, scale: Double = 1) -> some View {
        HStack {
            Text(title).frame(width: 145, alignment: .leading)
            Slider(value: value, in: range)
            Text("\(Int((value.wrappedValue * scale).rounded())) \(suffix)").monospacedDigit().frame(width: 55, alignment: .trailing)
        }
    }
}
