import CAdwaita
import CGtk4
import Foundation

typealias Widget = UnsafeMutablePointer<GtkWidget>

/// Small constructors that keep the window code readable.
enum UI {
    static func label(_ text: String, classes: [String] = []) -> Widget {
        let label = gtk_label_new(text)!
        for name in classes { gtk_widget_add_css_class(label, name) }
        return label
    }

    static func iconButton(_ icon: String, tooltip: String, flat: Bool = true, _ action: @escaping () -> Void) -> Widget {
        let button = gtk_button_new_from_icon_name(icon)!
        gtk_widget_set_tooltip_text(button, tooltip)
        // Icon-only buttons need a name for screen readers.
        setAccessibleLabel(button, tooltip)
        if flat { gtk_widget_add_css_class(button, "flat") }
        onSignal(raw(button), "clicked", action)
        return button
    }

    static func textButton(_ text: String, classes: [String] = [], _ action: @escaping () -> Void) -> Widget {
        let button = gtk_button_new_with_label(text)!
        for name in classes { gtk_widget_add_css_class(button, name) }
        onSignal(raw(button), "clicked", action)
        return button
    }

    static func box(_ orientation: GtkOrientation, spacing: Int32 = 0, _ children: [Widget] = []) -> Widget {
        let box = gtk_box_new(orientation, spacing)!
        for child in children { gtk_box_append(cast(box), child) }
        return box
    }

    static func append(_ box: Widget, _ child: Widget) { gtk_box_append(cast(box), child) }

    /// A search field that reports each edit, after GTK's short typing delay, to `changed`.
    static func searchEntry(placeholder: String, _ changed: @escaping (String) -> Void) -> Widget {
        let entry = gtk_search_entry_new()!
        gtk_search_entry_set_placeholder_text(cast(entry), placeholder)
        setAccessibleLabel(entry, placeholder)
        onSignal(raw(entry), "search-changed") { changed(String(cString: gtk_editable_get_text(OpaquePointer(entry)))) }
        return entry
    }

    /// An empty box that takes the spare width in a horizontal row.
    static func spacer() -> Widget {
        let spacer = box(GTK_ORIENTATION_HORIZONTAL)
        gtk_widget_set_hexpand(spacer, 1)
        return spacer
    }

    /// A list of rows that scrolls vertically only.
    static func scrolledList(_ list: Widget) -> Widget {
        let scroller = gtk_scrolled_window_new()!
        gtk_scrolled_window_set_policy(cast(scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC)
        gtk_scrolled_window_set_child(cast(scroller), list)
        gtk_widget_set_vexpand(scroller, 1)
        return scroller
    }

    /// A texture decoded from image bytes such as a JPEG, or nil when GDK cannot read them.
    /// The caller owns the returned reference.
    static func texture(_ data: Data) -> OpaquePointer? {
        let bytes = data.withUnsafeBytes { g_bytes_new($0.baseAddress, gsize($0.count)) }
        defer { g_bytes_unref(bytes) }
        return gdk_texture_new_from_bytes(bytes, nil)
    }

    static func removeAll(_ box: Widget) {
        while let child = gtk_widget_get_first_child(box) { gtk_box_remove(cast(box), child) }
    }

    /// An arrowless popover menu, without a model yet, for right-clicks on `widget`.
    static func contextPopover(on widget: Widget) -> Widget {
        let popover = gtk_popover_menu_new_from_model(nil)!
        gtk_popover_set_has_arrow(cast(popover), 0)
        gtk_widget_set_halign(popover, GTK_ALIGN_START)
        gtk_widget_set_parent(popover, widget)
        // Widgets only unparent the children they made themselves.
        onSignal(raw(widget), "destroy") { gtk_widget_unparent(popover) }
        return popover
    }

    /// Opens `popover` pointing at a point in its parent's coordinates.
    static func popup(_ popover: Widget, x: Double, y: Double) {
        var point = GdkRectangle(x: Int32(x), y: Int32(y), width: 1, height: 1)
        gtk_popover_set_pointing_to(cast(popover), &point)
        gtk_popover_popup(cast(popover))
    }

    static func setAccessibleLabel(_ widget: Widget, _ text: String) {
        var value = GValue()
        g_value_init(&value, GType(16 << 2)) // G_TYPE_STRING
        g_value_set_string(&value, text)
        var property = GTK_ACCESSIBLE_PROPERTY_LABEL
        gtk_accessible_update_property_value(OpaquePointer(widget), 1, &property, &value)
        g_value_unset(&value)
    }
}
