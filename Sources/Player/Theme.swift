import AppKit
import SwiftUI
import PlayerPresentation

struct ThemePalette: Codable, Equatable {
    var accent: String
    var background: String

    var isValid: Bool { Self.isHex(accent) && Self.isHex(background) }
    static func isHex(_ value: String) -> Bool { value.count == 6 && UInt32(value, radix: 16) != nil }
    static func color(_ hex: String) -> Color {
        let value = UInt32(hex, radix: 16) ?? 0
        return Color(red: Double((value >> 16) & 255) / 255,
                     green: Double((value >> 8) & 255) / 255, blue: Double(value & 255) / 255)
    }
    static func hex(_ color: Color) -> String? {
        guard let rgb = NSColor(color).usingColorSpace(.sRGB) else { return nil }
        return String(format: "%02X%02X%02X", Int((rgb.redComponent * 255).rounded()),
                      Int((rgb.greenComponent * 255).rounded()), Int((rgb.blueComponent * 255).rounded()))
    }
    static func luminance(_ hex: String) -> Double {
        let value = UInt32(hex, radix: 16) ?? 0
        func linear(_ channel: UInt32) -> Double {
            let c = Double(channel) / 255
            return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4)
        }
        return 0.2126 * linear((value >> 16) & 255) + 0.7152 * linear((value >> 8) & 255) + 0.0722 * linear(value & 255)
    }
    static func usesLightForeground(on background: String, isAccent: Bool = false) -> Bool {
        let luminance = luminance(background)
        let whiteContrast = 1.05 / (luminance + 0.05)
        let blackContrast = (luminance + 0.05) / 0.05
        // Favor white labels on stronger accent fills (including pure red),
        // switching to black for pale/bright fills. Body text uses maximum contrast.
        return whiteContrast >= blackContrast || (isAccent && whiteContrast >= 3)
    }
    var isDark: Bool { Self.usesLightForeground(on: background) }
    var colorScheme: ColorScheme { isDark ? .dark : .light }
    var surface: Color { Self.color(background) }
    var accentColor: Color { Self.color(accent) }
    var foreground: Color { isDark ? .white : .black }
    var accentForeground: Color { Self.usesLightForeground(on: accent, isAccent: true) ? .white : .black }
    var secondary: Color { foreground.opacity(0.65) }
    var control: Color { foreground.opacity(isDark ? 0.08 : 0.045) }
    var border: Color { foreground.opacity(0.16) }

    /// Keep the hue, but give the missing variant an appropriate surface brightness.
    func counterpart(light: Bool) -> ThemePalette {
        let source = NSColor(Self.color(background)).usingColorSpace(.sRGB)!
        let backgroundColor = NSColor(hue: source.hueComponent, saturation: min(source.saturationComponent, 0.16),
                                      brightness: light ? 0.96 : 0.12, alpha: 1)
        return ThemePalette(accent: accent, background: Self.hex(Color(backgroundColor))!)
    }
}

struct PlayerTheme: Codable, Identifiable, Equatable {
    let id: String
    var name: String
    var light: ThemePalette
    var dark: ThemePalette

    var isBuiltIn: Bool { !id.hasPrefix("custom:") }
    var isValid: Bool { !name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty && light.isValid && dark.isValid }
    func palette(for mode: String) -> ThemePalette { mode == "Light" ? light : dark }
    mutating func setPalette(_ palette: ThemePalette, for mode: String) {
        if mode == "Light" { light = palette } else { dark = palette }
    }
    static let builtIns: [PlayerTheme] = [
        PlayerTheme(id: "Mineral", name: "Mineral", light: .init(accent: "34778C", background: "E9EEF0"),
                    dark: .init(accent: AppIcon.defaultAccent, background: "152126")),
        PlayerTheme(id: "Graphite", name: "Graphite", light: .init(accent: "70549F", background: "F0F1F3"),
                    dark: .init(accent: "B9A7E8", background: "17191C")),
        PlayerTheme(id: "Paper", name: "Paper", light: .init(accent: "956329", background: "EEECE7"),
                    dark: .init(accent: "DDA76B", background: "25231F"))
    ]
}

/// Decode the previous single-palette format without rewriting or deleting its backup.
struct LegacySkin: Decodable {
    let id: String
    let name: String
    let accent: String
    let background: String
    let appearance: String?

    var theme: PlayerTheme {
        let original = ThemePalette(accent: accent, background: background)
        let light = appearance.map { $0 == "Light" } ?? !original.isDark
        return PlayerTheme(id: id, name: name, light: light ? original : original.counterpart(light: true),
                           dark: light ? original.counterpart(light: false) : original)
    }
}
