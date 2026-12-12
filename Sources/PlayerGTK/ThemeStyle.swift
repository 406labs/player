import CAdwaita
import CGtk4
import Foundation
import PlayerPresentation

/// The active theme across the app: one application-priority style sheet that replaces libadwaita's
/// named colors with the palette's, and the light or dark style that matches the palette's background.
final class ThemeStyle {
    private let preferences: ThemePreferences
    private let provider: UnsafeMutablePointer<GtkCssProvider>
    private let manager: OpaquePointer
    /// libadwaita 1.6 and later read colors from CSS variables, which GTK 4.14 can't parse.
    private let usesVariables = adw_get_major_version() > 1 || adw_get_minor_version() >= 6
    private var loadedCSS: String?

    init(preferences: ThemePreferences) {
        self.preferences = preferences
        provider = gtk_css_provider_new()
        manager = cast(adw_style_manager_get_default())
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), cast(provider),
                                                   guint(GTK_STYLE_PROVIDER_PRIORITY_APPLICATION))
        // System follows GNOME: its light or dark setting picks the palette.
        onPointerSignal(raw(manager), "notify::dark") { [weak self] _ in
            guard let self, self.preferences.appearance == .system else { return }
            self.followSystem()
        }
        let bridge = ObservationBridge(scheduler: GLibScheduler.shared)
        bridge.bind({ [weak preferences] in preferences.map { ($0.appearance, $0.currentPalette) } }) { [weak self] state in
            guard let self, let state else { return }
            self.apply(state.0, state.1)
        }
    }

    private func apply(_ appearance: AppearanceMode, _ palette: ThemePalette) {
        adw_style_manager_set_color_scheme(manager, Self.colorScheme(appearance, palette: palette))
        if appearance == .system { followSystem() }
        let css = Self.css(for: preferences.currentPalette, variables: usesVariables)
        guard css != loadedCSS else { return }
        loadedCSS = css
        gtk_css_provider_load_from_string(provider, css)
    }

    private func followSystem() {
        let dark = adw_style_manager_get_dark(manager) != 0
        if preferences.systemIsDark != dark { preferences.systemIsDark = dark }
    }

    // MARK: - Pure rules

    /// Light and Dark force the style the palette's background needs; System leaves it to GNOME.
    static func colorScheme(_ appearance: AppearanceMode, palette: ThemePalette) -> AdwColorScheme {
        guard appearance != .system else { return ADW_COLOR_SCHEME_DEFAULT }
        return palette.isDark ? ADW_COLOR_SCHEME_FORCE_DARK : ADW_COLOR_SCHEME_FORCE_LIGHT
    }

    /// libadwaita's named colors for a palette: every surface takes the background, text and controls
    /// the readable foreground, and accent-colored controls the accent.
    static func colors(for palette: ThemePalette) -> [(name: String, value: String)] {
        let background = palette.surface, foreground = palette.foreground
        // Raised surfaces stand slightly apart from the window, as libadwaita's own do.
        let raised = (palette.isDark ? ThemeRGBA.white.opacity(0.08) : ThemeRGBA.white.opacity(0.6)).over(background)
        let sidebar = foreground.opacity(palette.isDark ? 0.04 : 0.03).over(background)
        let fg = css(foreground), bg = css(background)
        return [
            ("accent_bg_color", css(palette.accentColor)),
            ("accent_fg_color", css(palette.accentForeground)),
            ("accent_color", css(palette.accentColor)),
            ("window_bg_color", bg), ("window_fg_color", fg),
            ("view_bg_color", bg), ("view_fg_color", fg),
            ("headerbar_bg_color", bg), ("headerbar_fg_color", fg),
            ("headerbar_backdrop_color", bg), ("headerbar_border_color", fg),
            ("sidebar_bg_color", css(sidebar)), ("sidebar_fg_color", fg), ("sidebar_backdrop_color", css(sidebar)),
            ("secondary_sidebar_bg_color", css(sidebar)), ("secondary_sidebar_fg_color", fg),
            ("secondary_sidebar_backdrop_color", css(sidebar)),
            ("card_bg_color", css(palette.control)), ("card_fg_color", fg),
            ("dialog_bg_color", bg), ("dialog_fg_color", fg),
            ("popover_bg_color", css(raised)), ("popover_fg_color", fg),
            ("thumbnail_bg_color", css(raised)), ("thumbnail_fg_color", fg)
        ]
    }

    /// The style sheet for a palette. `variables` adds the CSS variables libadwaita 1.6 and later read.
    static func css(for palette: ThemePalette, variables: Bool) -> String {
        let colors = colors(for: palette)
        var css = colors.map { "@define-color \($0.name) \($0.value);\n" }.joined()
        if variables {
            css += ":root {\n"
            css += colors.map { "  --\($0.name.replacingOccurrences(of: "_", with: "-")): \($0.value);\n" }.joined()
            css += "}\n"
        }
        return css
    }

    static func css(_ color: ThemeRGBA) -> String {
        guard color.alpha < 1 else { return "#" + color.hex }
        func channel(_ value: Double) -> Int { Int((value * 255).rounded()) }
        let alpha = String(format: "%g", (color.alpha * 1000).rounded() / 1000)
        return "rgba(\(channel(color.red)), \(channel(color.green)), \(channel(color.blue)), \(alpha))"
    }
}
