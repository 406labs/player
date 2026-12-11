import CAdwaita
import CGtk4
import Foundation
import PlayerPresentation

/// Linked toggle buttons that act as one choice, like the macOS segmented control.
final class SegmentedChoice<Value: Equatable> {
    let widget: Widget
    private let options: [(title: String, value: Value)]
    private var buttons: [Widget] = []
    private var updating = false
    var onChange: ((Value) -> Void)?

    init(_ label: String, _ options: [(title: String, value: Value)]) {
        self.options = options
        widget = UI.box(GTK_ORIENTATION_HORIZONTAL)
        gtk_widget_add_css_class(widget, "linked")
        gtk_widget_set_valign(widget, GTK_ALIGN_CENTER)
        UI.setAccessibleLabel(widget, label)
        for (index, option) in options.enumerated() {
            let button = gtk_toggle_button_new_with_label(option.title)!
            if let first = buttons.first { gtk_toggle_button_set_group(cast(button), cast(first)) }
            // The buttons keep the choice alive; it holds no references to them.
            onSignal(raw(button), "toggled") { [self] in
                guard !updating, gtk_toggle_button_get_active(cast(button)) != 0 else { return }
                onChange?(options[index].value)
            }
            buttons.append(button)
            UI.append(widget, button)
        }
    }

    func select(_ value: Value) {
        guard let index = options.firstIndex(where: { $0.value == value }) else { return }
        updating = true
        gtk_toggle_button_set_active(cast(buttons[index]), 1)
        updating = false
    }
}

/// Cairo drawing for theme cards and the editor's preview, each in its own palette.
enum ThemeDrawing {
    static func setColor(_ context: OpaquePointer?, _ color: ThemeRGBA) {
        cairo_set_source_rgba(context, color.red, color.green, color.blue, color.alpha)
    }

    static func roundedRect(_ context: OpaquePointer?, _ x: Double, _ y: Double, _ width: Double, _ height: Double, _ radius: Double) {
        let r = min(radius, width / 2, height / 2)
        cairo_new_sub_path(context)
        cairo_arc(context, x + width - r, y + r, r, -Double.pi / 2, 0)
        cairo_arc(context, x + width - r, y + height - r, r, 0, Double.pi / 2)
        cairo_arc(context, x + r, y + height - r, r, Double.pi / 2, Double.pi)
        cairo_arc(context, x + r, y + r, r, Double.pi, 3 * Double.pi / 2)
        cairo_close_path(context)
    }

    static func fill(_ context: OpaquePointer?, _ color: ThemeRGBA, _ x: Double, _ y: Double, _ width: Double, _ height: Double,
                     radius: Double) {
        roundedRect(context, x, y, width, height, radius)
        setColor(context, color)
        cairo_fill(context)
    }

    /// A play triangle inside the given square.
    static func play(_ context: OpaquePointer?, _ color: ThemeRGBA, x: Double, y: Double, size: Double) {
        cairo_move_to(context, x + size * 0.28, y + size * 0.22)
        cairo_line_to(context, x + size * 0.28, y + size * 0.78)
        cairo_line_to(context, x + size * 0.78, y + size * 0.5)
        cairo_close_path(context)
        setColor(context, color)
        cairo_fill(context)
    }

    /// Lays out text in the widget's font; returns its size. `markup` wraps the escaped text, e.g. `<b>%@</b>`.
    @discardableResult
    static func text(_ widget: Widget, _ context: OpaquePointer?, _ string: String, x: Double, y: Double, color: ThemeRGBA,
                     markup: String = "%@", width: Double? = nil, wrap: Bool = false, draw: Bool = true) -> (width: Double, height: Double) {
        let layout = gtk_widget_create_pango_layout(widget, nil)
        defer { g_object_unref(gpointer(layout)) }
        let escaped = g_markup_escape_text(string, -1)!
        pango_layout_set_markup(layout, markup.replacingOccurrences(of: "%@", with: String(cString: escaped)), -1)
        g_free(escaped)
        if let width {
            pango_layout_set_width(layout, Int32(max(0, width) * Double(PANGO_SCALE)))
            if wrap { pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR) }
            else { pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END) }
        }
        var pixelWidth: Int32 = 0, pixelHeight: Int32 = 0
        pango_layout_get_pixel_size(layout, &pixelWidth, &pixelHeight)
        if draw {
            cairo_move_to(context, x, y)
            setColor(context, color)
            pango_cairo_show_layout(context, layout)
        }
        return (Double(pixelWidth), Double(pixelHeight))
    }

    /// A gallery card: the palette's accent, text and both backgrounds, the name and a selection mark.
    /// `outline` is the app's text color, for the card's border.
    static func card(_ widget: Widget, _ context: OpaquePointer?, theme: PlayerTheme, mode: PaletteMode, selected: Bool,
                     outline: ThemeRGBA) {
        let width = Double(gtk_widget_get_width(widget)), height = Double(gtk_widget_get_height(widget))
        let palette = theme.palette(for: mode), foreground = palette.foreground
        fill(context, palette.surface, 0, 0, width, height, radius: 8)

        fill(context, palette.accentColor, 10, 10, 26, 26, radius: 6)
        play(context, palette.accentForeground, x: 10, y: 10, size: 26)
        let barSpace = max(0, width - 44 - 44)
        fill(context, foreground.opacity(0.65), 44, 16, min(56, barSpace), 4, radius: 2)
        fill(context, foreground.opacity(0.2), 44, 25, min(36, barSpace), 4, radius: 2)
        for (index, surface) in [theme.light.surface, theme.dark.surface].enumerated() {
            cairo_new_sub_path(context)
            cairo_arc(context, width - 31 + Double(index) * 13, 23, 5, 0, 2 * Double.pi)
            setColor(context, surface)
            cairo_fill_preserve(context)
            setColor(context, foreground.opacity(0.25))
            cairo_set_line_width(context, 1)
            cairo_stroke(context)
        }

        let nameSize = text(widget, context, theme.name, x: 0, y: 0, color: foreground, markup: "<span weight=\"500\">%@</span>",
                            width: width - 44, draw: false)
        text(widget, context, theme.name, x: 10, y: 46 + (height - 46 - nameSize.height) / 2, color: foreground,
             markup: "<span weight=\"500\">%@</span>", width: width - 44)
        let center = (x: width - 18, y: 46 + (height - 46) / 2)
        cairo_new_sub_path(context)
        cairo_arc(context, center.x, center.y, 7, 0, 2 * Double.pi)
        if selected {
            setColor(context, foreground)
            cairo_fill(context)
            cairo_move_to(context, center.x - 3.5, center.y)
            cairo_line_to(context, center.x - 1, center.y + 2.5)
            cairo_line_to(context, center.x + 3.5, center.y - 2.5)
            setColor(context, palette.surface)
            cairo_set_line_width(context, 1.6)
            cairo_stroke(context)
        } else {
            setColor(context, foreground.opacity(0.2))
            cairo_set_line_width(context, 1.2)
            cairo_stroke(context)
        }

        let line = selected ? 2.0 : 1.0
        roundedRect(context, line / 2, line / 2, width - line, height - line, 8 - line / 2)
        setColor(context, selected ? outline : outline.opacity(0.15))
        cairo_set_line_width(context, line)
        cairo_stroke(context)
    }

    /// The editor's preview: a small page drawn entirely in one palette.
    static func sample(_ widget: Widget, _ context: OpaquePointer?, palette: ThemePalette) {
        let width = Double(gtk_widget_get_width(widget)), height = Double(gtk_widget_get_height(widget))
        let foreground = palette.foreground, secondary = palette.secondary, inner = width - 36
        fill(context, palette.surface, 0, 0, width, height, radius: 10)
        roundedRect(context, 0.5, 0.5, width - 1, height - 1, 10)
        setColor(context, palette.border)
        cairo_set_line_width(context, 1)
        cairo_stroke(context)

        var y = 18.0
        fill(context, palette.accentColor, 18, y + 2, 20, 15, radius: 3)
        play(context, palette.surface, x: 20.5, y: y + 2, size: 15)
        let title = text(widget, context, "Player", x: 46, y: y, color: foreground, markup: "<span weight=\"600\">%@</span>")
        let preview = text(widget, context, "Preview", x: 0, y: 0, color: secondary, draw: false)
        text(widget, context, "Preview", x: width - 18 - preview.width, y: y, color: secondary)
        y += max(title.height, 19) + 16
        cairo_rectangle(context, 18, y, inner, 1)
        setColor(context, palette.border)
        cairo_fill(context)
        y += 1 + 16
        y += text(widget, context, "Your next episode", x: 18, y: y, color: foreground,
                  markup: "<span size=\"large\" weight=\"600\">%@</span>", width: inner, wrap: true).height + 16
        y += text(widget, context, "Text, fields, and controls follow this palette.", x: 18, y: y, color: secondary,
                  width: inner, wrap: true).height + 16

        fill(context, palette.control, 18, y, inner, 38, radius: 6)
        roundedRect(context, 18.5, y + 0.5, inner - 1, 37, 6)
        setColor(context, palette.border)
        cairo_stroke(context)
        cairo_new_sub_path(context)
        cairo_arc(context, 33, y + 17.5, 4.5, 0, 2 * Double.pi)
        cairo_move_to(context, 36.3, y + 20.8)
        cairo_line_to(context, 40, y + 24.5)
        setColor(context, secondary)
        cairo_set_line_width(context, 1.6)
        cairo_stroke(context)
        let search = text(widget, context, "Search history", x: 0, y: 0, color: secondary, draw: false)
        text(widget, context, "Search history", x: 48, y: y + (38 - search.height) / 2, color: secondary)
        y += 38 + 16

        let label = text(widget, context, "Resume playback", x: 0, y: 0, color: palette.accentForeground,
                         markup: "<span weight=\"500\">%@</span>", draw: false)
        fill(context, palette.accentColor, 18, y, 12 + 14 + 8 + label.width + 12, 36, radius: 7)
        play(context, palette.accentForeground, x: 28, y: y + 11, size: 14)
        text(widget, context, "Resume playback", x: 52, y: y + (36 - label.height) / 2, color: palette.accentForeground,
             markup: "<span weight=\"500\">%@</span>")
        y += 36 + 16

        fill(context, palette.control, 18, y, inner, 4, radius: 2)
        fill(context, palette.accentColor, 18, y, inner * 0.6, 4, radius: 2)
        y += 4 + 16
        text(widget, context, "24:18", x: 18, y: y, color: secondary)
        let left = text(widget, context, "16:42 left", x: 0, y: 0, color: secondary, draw: false)
        text(widget, context, "16:42 left", x: width - 18 - left.width, y: y, color: secondary)
    }

    /// A small round swatch.
    static func dot(_ widget: Widget, _ context: OpaquePointer?, color: ThemeRGBA) {
        let size = Double(min(gtk_widget_get_width(widget), gtk_widget_get_height(widget)))
        cairo_arc(context, size / 2, size / 2, size / 2, 0, 2 * Double.pi)
        setColor(context, color)
        cairo_fill(context)
    }
}

/// Edits both palettes of a theme in a draft; the app changes only when the theme is saved.
final class ThemeEditor {
    let dialog: UnsafeMutablePointer<AdwDialog>
    private let preferences: ThemePreferences
    private let original: PlayerTheme
    private var draft: PlayerTheme
    private var mode: PaletteMode
    private let nameField: Widget
    private let nameError: Widget
    private let saveButton: Widget
    private let preview: Widget
    private var colorRows: [(accent: Bool, hex: Widget, button: Widget)] = []
    private var dots: [Widget] = []
    private var updating = false

    init(theme: PlayerTheme, mode: PaletteMode, preferences: ThemePreferences, onClosed: @escaping () -> Void) {
        self.preferences = preferences
        original = theme
        draft = theme
        self.mode = mode
        dialog = adw_dialog_new()
        adw_dialog_set_title(dialog, "Customize theme")
        adw_dialog_set_content_width(dialog, 700)

        let title = UI.label("Customize theme", classes: ["title-2"])
        let subtitle = UI.label("Edit each palette. Your app changes when you save.", classes: ["dim-label"])
        for label in [title, subtitle] { gtk_label_set_xalign(cast(label), 0) }
        let heading = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 6, [title, subtitle])

        nameField = gtk_entry_new()
        gtk_entry_set_placeholder_text(cast(nameField), "Theme name")
        gtk_editable_set_text(OpaquePointer(nameField), theme.name)
        gtk_entry_set_activates_default(cast(nameField), 1)
        gtk_widget_set_hexpand(nameField, 1)
        UI.setAccessibleLabel(nameField, "Theme name")
        let nameLabel = UI.label("Name")
        gtk_label_set_xalign(cast(nameLabel), 0)
        gtk_widget_set_size_request(nameLabel, 50, -1)
        nameError = UI.label("", classes: ["dim-label"])
        gtk_label_set_xalign(cast(nameError), 0)
        let nameRow = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [nameLabel, nameField])

        let paletteHeading = UI.label("Palette", classes: ["heading"])
        gtk_label_set_xalign(cast(paletteHeading), 0)
        let modes = SegmentedChoice("Edit palette", PaletteMode.allCases.map { ($0.rawValue, $0) })
        gtk_widget_set_halign(modes.widget, GTK_ALIGN_START)
        modes.select(mode)
        let reset = UI.textButton("Reset this palette") {}
        gtk_widget_set_halign(reset, GTK_ALIGN_START)
        let caption = UI.label("Text and controls adapt to the background for readable contrast.", classes: ["dim-label"])
        gtk_label_set_wrap(cast(caption), 1)
        gtk_label_set_xalign(cast(caption), 0)
        let controls = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 18, [paletteHeading, modes.widget])
        gtk_widget_set_size_request(controls, 240, -1)

        preview = gtk_drawing_area_new()
        gtk_widget_set_size_request(preview, 320, 340)
        gtk_widget_set_hexpand(preview, 1)
        UI.setAccessibleLabel(preview, "Theme preview")
        let body = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 24, [controls, preview])

        let swatches = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 6)
        for (index, mode) in PaletteMode.allCases.enumerated() {
            let dot = gtk_drawing_area_new()!
            gtk_widget_set_size_request(dot, 10, 10)
            gtk_widget_set_valign(dot, GTK_ALIGN_CENTER)
            if index > 0 { gtk_widget_set_margin_start(dot, 8) }
            dots.append(dot)
            UI.append(swatches, dot)
            UI.append(swatches, UI.label(mode.rawValue, classes: ["dim-label"]))
        }
        let cancel = UI.textButton("Cancel") {}
        saveButton = UI.textButton("Save theme", classes: ["suggested-action"]) {}
        let footer = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [swatches, UI.spacer(), cancel, saveButton])

        let content = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 20, [heading, nameRow, nameError, body,
                                                                     gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), footer])
        for margin in [gtk_widget_set_margin_top, gtk_widget_set_margin_bottom, gtk_widget_set_margin_start, gtk_widget_set_margin_end] {
            margin(content, 24)
        }
        adw_dialog_set_child(dialog, content)
        adw_dialog_set_default_widget(dialog, saveButton)

        UI.append(controls, colorRow("Accent", accent: true))
        UI.append(controls, colorRow("Background", accent: false))
        UI.append(controls, reset)
        UI.append(controls, caption)

        setDrawFunc(preview) { [weak self] context in
            guard let self else { return }
            ThemeDrawing.sample(self.preview, context, palette: self.draft.palette(for: self.mode))
        }
        for (dot, mode) in zip(dots, PaletteMode.allCases) {
            setDrawFunc(dot) { [weak self] context in
                guard let self else { return }
                ThemeDrawing.dot(dot, context, color: self.draft.palette(for: mode).accentColor)
            }
        }
        modes.onChange = { [weak self] mode in self?.mode = mode; self?.refresh() }
        onSignal(raw(reset), "clicked") { [weak self] in
            guard let self else { return }
            self.draft.setPalette(self.original.palette(for: self.mode), for: self.mode)
            self.refresh()
        }
        onSignal(raw(nameField), "changed") { [weak self] in
            guard let self else { return }
            self.draft.name = String(cString: gtk_editable_get_text(OpaquePointer(self.nameField)))
            self.validate()
        }
        onSignal(raw(cancel), "clicked") { [weak self] in self.map { _ = adw_dialog_close($0.dialog) } }
        onSignal(raw(saveButton), "clicked") { [weak self] in
            guard let self, self.preferences.saveTheme(self.draft) else { return }
            adw_dialog_close(self.dialog)
        }
        onSignal(raw(dialog), "closed", onClosed)
        refresh()
    }

    func present(in parent: Widget) { adw_dialog_present(dialog, parent) }

    /// A color with its hex value and a picker; picking changes the shown palette of the draft.
    private func colorRow(_ title: String, accent: Bool) -> Widget {
        let hex = UI.label("", classes: ["monospace", "dim-label"])
        let colorDialog = gtk_color_dialog_new()!
        gtk_color_dialog_set_with_alpha(colorDialog, 0)
        gtk_color_dialog_set_title(colorDialog, title)
        let button = gtk_color_dialog_button_new(colorDialog)!
        UI.setAccessibleLabel(button, title)
        colorRows.append((accent, hex, button))
        onPointerSignal(raw(button), "notify::rgba") { [weak self] _ in
            guard let self, !self.updating, let rgba = gtk_color_dialog_button_get_rgba(OpaquePointer(button))?.pointee else { return }
            let value = ThemeRGBA(red: Double(rgba.red), green: Double(rgba.green), blue: Double(rgba.blue)).hex
            var palette = self.draft.palette(for: self.mode)
            if accent { palette.accent = value } else { palette.background = value }
            guard palette != self.draft.palette(for: self.mode) else { return }
            self.draft.setPalette(palette, for: self.mode)
            self.refresh()
        }
        return UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 8, [UI.label(title), UI.spacer(), hex, button])
    }

    /// Shows the draft: the edited palette's colors, the preview and both accent swatches.
    private func refresh() {
        let palette = draft.palette(for: mode)
        updating = true
        for row in colorRows {
            let value = row.accent ? palette.accent : palette.background
            gtk_label_set_text(cast(row.hex), "#" + value)
            let color = ThemeRGBA(hex: value)
            var rgba = GdkRGBA(red: Float(color.red), green: Float(color.green), blue: Float(color.blue), alpha: 1)
            gtk_color_dialog_button_set_rgba(OpaquePointer(row.button), &rgba)
        }
        updating = false
        gtk_widget_queue_draw(preview)
        for dot in dots { gtk_widget_queue_draw(dot) }
        validate()
    }

    private func validate() {
        let error = preferences.themeNameError(draft.name, excluding: draft.id)
        gtk_label_set_text(cast(nameError), error ?? "")
        gtk_widget_set_visible(nameError, error == nil ? 0 : 1)
        gtk_widget_set_sensitive(saveButton, error == nil && draft.isValid ? 1 : 0)
    }
}
