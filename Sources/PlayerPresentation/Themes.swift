import Foundation
import Observation

/// A color with components from 0 to 1.
public struct ThemeRGBA: Equatable, Sendable {
    public var red: Double
    public var green: Double
    public var blue: Double
    public var alpha: Double

    public init(red: Double, green: Double, blue: Double, alpha: Double = 1) {
        self.red = red; self.green = green; self.blue = blue; self.alpha = alpha
    }

    /// An opaque color from six hex digits; black when they don't parse.
    public init(hex: String) {
        let value = UInt32(hex, radix: 16) ?? 0
        self.init(red: Double((value >> 16) & 255) / 255, green: Double((value >> 8) & 255) / 255,
                  blue: Double(value & 255) / 255)
    }

    public static let white = ThemeRGBA(red: 1, green: 1, blue: 1)
    public static let black = ThemeRGBA(red: 0, green: 0, blue: 0)

    public func opacity(_ alpha: Double) -> ThemeRGBA { ThemeRGBA(red: red, green: green, blue: blue, alpha: alpha) }

    /// Six uppercase hex digits, ignoring alpha.
    public var hex: String {
        String(format: "%02X%02X%02X", Int((red * 255).rounded()), Int((green * 255).rounded()), Int((blue * 255).rounded()))
    }

    /// This color laid over `base` at its alpha, as an opaque color.
    public func over(_ base: ThemeRGBA) -> ThemeRGBA {
        func mix(_ top: Double, _ bottom: Double) -> Double { top * alpha + bottom * (1 - alpha) }
        return ThemeRGBA(red: mix(red, base.red), green: mix(green, base.green), blue: mix(blue, base.blue))
    }
}

/// One palette of a theme: an accent and a background, from which text and control colors follow.
/// The same rules as the macOS app's palettes.
public struct ThemePalette: Codable, Equatable, Sendable {
    public var accent: String
    public var background: String

    public init(accent: String, background: String) {
        self.accent = accent
        self.background = background
    }

    public var isValid: Bool { Self.isHex(accent) && Self.isHex(background) }
    public static func isHex(_ value: String) -> Bool { value.count == 6 && UInt32(value, radix: 16) != nil }

    public static func luminance(_ hex: String) -> Double {
        let value = UInt32(hex, radix: 16) ?? 0
        func linear(_ channel: UInt32) -> Double {
            let c = Double(channel) / 255
            return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4)
        }
        return 0.2126 * linear((value >> 16) & 255) + 0.7152 * linear((value >> 8) & 255) + 0.0722 * linear(value & 255)
    }

    public static func usesLightForeground(on background: String, isAccent: Bool = false) -> Bool {
        let luminance = luminance(background)
        let whiteContrast = 1.05 / (luminance + 0.05)
        let blackContrast = (luminance + 0.05) / 0.05
        // Favor white labels on stronger accent fills (including pure red),
        // switching to black for pale/bright fills. Body text uses maximum contrast.
        return whiteContrast >= blackContrast || (isAccent && whiteContrast >= 3)
    }

    public var isDark: Bool { Self.usesLightForeground(on: background) }
    public var surface: ThemeRGBA { ThemeRGBA(hex: background) }
    public var accentColor: ThemeRGBA { ThemeRGBA(hex: accent) }
    public var foreground: ThemeRGBA { isDark ? .white : .black }
    public var accentForeground: ThemeRGBA { Self.usesLightForeground(on: accent, isAccent: true) ? .white : .black }
    public var secondary: ThemeRGBA { foreground.opacity(0.65) }
    public var control: ThemeRGBA { foreground.opacity(isDark ? 0.08 : 0.045) }
    public var border: ThemeRGBA { foreground.opacity(0.16) }

    /// Keep the hue, but give the missing variant an appropriate surface brightness.
    public func counterpart(light: Bool) -> ThemePalette {
        let color = surface
        let high = max(color.red, color.green, color.blue), low = min(color.red, color.green, color.blue)
        let saturation = high == 0 ? 0 : (high - low) / high
        let hue = Self.hue(color, high: high, low: low)
        let background = Self.color(hue: hue, saturation: min(saturation, 0.16), brightness: light ? 0.96 : 0.12)
        return ThemePalette(accent: accent, background: background.hex)
    }

    /// Hue from 0 to 1, as in HSB; 0 for greys.
    static func hue(_ color: ThemeRGBA, high: Double, low: Double) -> Double {
        let delta = high - low
        guard delta > 0 else { return 0 }
        var hue: Double
        if high == color.red { hue = (color.green - color.blue) / delta }
        else if high == color.green { hue = 2 + (color.blue - color.red) / delta }
        else { hue = 4 + (color.red - color.green) / delta }
        hue /= 6
        return hue < 0 ? hue + 1 : hue
    }

    static func color(hue: Double, saturation: Double, brightness: Double) -> ThemeRGBA {
        let sector = (hue * 6).truncatingRemainder(dividingBy: 6)
        let index = Int(sector), fraction = sector - Double(index)
        let p = brightness * (1 - saturation)
        let q = brightness * (1 - saturation * fraction)
        let t = brightness * (1 - saturation * (1 - fraction))
        let v = brightness
        switch index {
        case 0: return ThemeRGBA(red: v, green: t, blue: p)
        case 1: return ThemeRGBA(red: q, green: v, blue: p)
        case 2: return ThemeRGBA(red: p, green: v, blue: t)
        case 3: return ThemeRGBA(red: p, green: q, blue: v)
        case 4: return ThemeRGBA(red: t, green: p, blue: v)
        default: return ThemeRGBA(red: v, green: p, blue: q)
        }
    }
}

/// Which of a theme's two palettes is showing.
public enum PaletteMode: String, CaseIterable, Sendable {
    case light = "Light", dark = "Dark"
}

/// A named pair of palettes. Saved themes have ids starting with "custom:"; the JSON matches the macOS app's.
public struct PlayerTheme: Codable, Identifiable, Equatable, Sendable {
    public let id: String
    public var name: String
    public var light: ThemePalette
    public var dark: ThemePalette

    public init(id: String, name: String, light: ThemePalette, dark: ThemePalette) {
        self.id = id; self.name = name; self.light = light; self.dark = dark
    }

    public var isBuiltIn: Bool { !id.hasPrefix("custom:") }
    public var isValid: Bool { !name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty && light.isValid && dark.isValid }
    public func palette(for mode: PaletteMode) -> ThemePalette { mode == .light ? light : dark }
    public mutating func setPalette(_ palette: ThemePalette, for mode: PaletteMode) {
        if mode == .light { light = palette } else { dark = palette }
    }

    public static let builtIns: [PlayerTheme] = [
        PlayerTheme(id: "Mineral", name: "Mineral", light: .init(accent: "34778C", background: "E9EEF0"),
                    dark: .init(accent: "A8D4E0", background: "152126")),
        PlayerTheme(id: "Graphite", name: "Graphite", light: .init(accent: "70549F", background: "F0F1F3"),
                    dark: .init(accent: "B9A7E8", background: "17191C")),
        PlayerTheme(id: "Paper", name: "Paper", light: .init(accent: "956329", background: "EEECE7"),
                    dark: .init(accent: "DDA76B", background: "25231F"))
    ]
}

/// The app's light or dark style. System follows the desktop setting.
public enum AppearanceMode: String, CaseIterable, Sendable {
    case system = "System", light = "Light", dark = "Dark"

    public var title: String { rawValue }
}

/// The chosen theme, light or dark appearance and saved themes, stored as the macOS app stores them:
/// `skin` and `appearance` in the `appearancePreferences` dictionary, saved themes as JSON under `themes`.
@Observable
public final class ThemePreferences {
    @ObservationIgnored private let defaults: UserDefaults

    /// The selected theme's id.
    public var skin: String { didSet { save() } }
    public var appearance: AppearanceMode { didSet { save() } }
    public private(set) var customThemes: [PlayerTheme] {
        didSet {
            if let data = try? JSONEncoder().encode(customThemes) { defaults.set(data, forKey: "themes") }
            save()
        }
    }
    /// The desktop's dark setting, which System follows. The app keeps it current; it is not stored.
    public var systemIsDark = true

    public init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        let stored = defaults.dictionary(forKey: "appearancePreferences") ?? [:]
        let loaded = (defaults.data(forKey: "themes").flatMap { try? JSONDecoder().decode([PlayerTheme].self, from: $0) } ?? [])
            .filter { !$0.isBuiltIn && $0.isValid }
        customThemes = loaded
        let savedSkin = stored["skin"] as? String ?? "Mineral"
        skin = PlayerTheme.builtIns.contains(where: { $0.id == savedSkin }) || loaded.contains(where: { $0.id == savedSkin })
            ? savedSkin : "Mineral"
        appearance = (stored["appearance"] as? String).flatMap(AppearanceMode.init(rawValue:)) ?? .dark
    }

    public var resolvedMode: PaletteMode {
        switch appearance {
        case .system: return systemIsDark ? .dark : .light
        case .light: return .light
        case .dark: return .dark
        }
    }
    public var allThemes: [PlayerTheme] { PlayerTheme.builtIns + customThemes }
    public var selectedTheme: PlayerTheme { allThemes.first { $0.id == skin } ?? PlayerTheme.builtIns[0] }
    public var currentPalette: ThemePalette { selectedTheme.palette(for: resolvedMode) }

    public static let maxThemeNameLength = 60

    public func themeNameError(_ name: String, excluding id: String? = nil) -> String? {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        if trimmed.isEmpty { return "Enter a name for this theme." }
        if trimmed.count > Self.maxThemeNameLength {
            return "Use a name with \(Self.maxThemeNameLength) characters or fewer."
        }
        if allThemes.contains(where: { $0.id != id && $0.name.caseInsensitiveCompare(trimmed) == .orderedSame }) {
            return "A theme with this name already exists."
        }
        return nil
    }

    /// The selected theme to edit; a built-in, or any theme when `copy` is set, becomes a new saved theme named "<name> Copy".
    public func draftTheme(copy: Bool = false) -> PlayerTheme {
        var theme = selectedTheme
        if theme.isBuiltIn || copy {
            theme = PlayerTheme(id: "custom:" + UUID().uuidString, name: copyName(of: theme.name), light: theme.light, dark: theme.dark)
        }
        return theme
    }

    /// "<name> Copy", then "<name> Copy 2" and up, shortening the name so the result stays within the length limit.
    private func copyName(of original: String) -> String {
        var suffix = 1
        while true {
            let tail = suffix == 1 ? " Copy" : " Copy \(suffix)"
            let stem = original.prefix(max(0, Self.maxThemeNameLength - tail.count))
                .trimmingCharacters(in: .whitespacesAndNewlines)
            let name = stem + tail
            if themeNameError(name) == nil { return name }
            suffix += 1
        }
    }

    /// Stores a saved theme and selects it; false when it can't be saved.
    @discardableResult public func saveTheme(_ draft: PlayerTheme) -> Bool {
        guard !draft.isBuiltIn, draft.isValid, themeNameError(draft.name, excluding: draft.id) == nil else { return false }
        var theme = draft
        theme.name = theme.name.trimmingCharacters(in: .whitespacesAndNewlines)
        if let index = customThemes.firstIndex(where: { $0.id == theme.id }) { customThemes[index] = theme }
        else { customThemes.append(theme) }
        skin = theme.id
        return true
    }

    /// Removes a saved theme; deleting the selected one switches to Mineral.
    public func deleteTheme(id: String) {
        guard customThemes.contains(where: { $0.id == id }) else { return }
        if skin == id { skin = "Mineral" }
        customThemes.removeAll { $0.id == id }
    }

    /// Mineral in Dark mode; saved themes are kept.
    public func resetTheme() { skin = "Mineral"; appearance = .dark }

    private func save() {
        // Keep keys this object doesn't own intact.
        var stored = defaults.dictionary(forKey: "appearancePreferences") ?? [:]
        stored["skin"] = skin
        stored["appearance"] = appearance.rawValue
        defaults.set(stored, forKey: "appearancePreferences")
        // Foundation on Linux writes settings to disk only when asked; a crash must not lose a change.
        defaults.synchronize()
    }
}
