import AppKit
import SwiftUI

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

    init(defaults: UserDefaults? = nil) {
        // UI smoke tests never change the user's preferences.
        self.defaults = defaults ?? (CommandLine.arguments.contains("--smoke-test")
            ? UserDefaults(suiteName: "com.carlos.player.smoke-preferences")! : .standard)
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
    func reset() {
        controllerHeight = 48; skin = "Mineral"; appearance = "Dark"; previousNext = true; accentHex = AppIcon.defaultAccent; backgroundOverrides = [:]
    }
}

struct PreferencesView: View {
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
                Text("Changes apply immediately.").font(.caption).foregroundStyle(.secondary)
                Spacer()
                Button("Restore defaults") { preferences.reset() }
            }
        }
        .padding(24).frame(width: 500).fixedSize(horizontal: false, vertical: true)
        .background(preferences.surface)
        .tint(preferences.accentColor).preferredColorScheme(preferences.colorScheme)
    }
}
