import CGtk4

/// Holds a Swift closure for a GObject signal. GLib releases it when the handler is disconnected.
private final class SignalBox<Handler> {
    let handler: Handler
    init(_ handler: Handler) { self.handler = handler }
}

private let releaseBox: GClosureNotify = { data, _ in
    guard let data else { return }
    Unmanaged<AnyObject>.fromOpaque(data).release()
}

@discardableResult
private func connect<Handler, Thunk>(_ object: UnsafeMutableRawPointer?, _ signal: String, _ handler: Handler, thunk: Thunk) -> gulong {
    let box = Unmanaged.passRetained(SignalBox(handler) as AnyObject).toOpaque()
    return g_signal_connect_data(object, signal, unsafeBitCast(thunk, to: GCallback.self), box, releaseBox, GConnectFlags(rawValue: 0))
}

private func handler<Handler>(_ data: gpointer?) -> Handler {
    (Unmanaged<AnyObject>.fromOpaque(data!).takeUnretainedValue() as! SignalBox<Handler>).handler
}

/// Signals shaped `void (*)(GObject *, gpointer)`, such as `clicked` or `activate`.
@discardableResult
func onSignal(_ object: UnsafeMutableRawPointer?, _ signal: String, _ action: @escaping () -> Void) -> gulong {
    let thunk: @convention(c) (gpointer?, gpointer?) -> Void = { _, data in
        (handler(data) as () -> Void)()
    }
    return connect(object, signal, action, thunk: thunk)
}

/// Signals shaped `gboolean (*)(GObject *, gpointer)`, such as `close-request`.
@discardableResult
func onBoolSignal(_ object: UnsafeMutableRawPointer?, _ signal: String, _ action: @escaping () -> Bool) -> gulong {
    let thunk: @convention(c) (gpointer?, gpointer?) -> gboolean = { _, data in
        (handler(data) as () -> Bool)() ? 1 : 0
    }
    return connect(object, signal, action, thunk: thunk)
}

/// Signals shaped `void (*)(GObject *, gpointer arg, gpointer)`, such as `notify` or `open`.
@discardableResult
func onPointerSignal(_ object: UnsafeMutableRawPointer?, _ signal: String, _ action: @escaping (UnsafeMutableRawPointer?) -> Void) -> gulong {
    let thunk: @convention(c) (gpointer?, gpointer?, gpointer?) -> Void = { _, argument, data in
        (handler(data) as (UnsafeMutableRawPointer?) -> Void)(argument)
    }
    return connect(object, signal, action, thunk: thunk)
}

/// Adds a plain `GSimpleAction` to `map` that runs `action` with its parameter, typed by `parameterType` when given.
/// Returns the action, which `map` owns.
@discardableResult
func addAction(_ name: String, parameterType: OpaquePointer? = nil, to map: OpaquePointer,
               _ action: @escaping (UnsafeMutableRawPointer?) -> Void) -> OpaquePointer {
    let simple = g_simple_action_new(name, parameterType)!
    onPointerSignal(raw(simple), "activate", action)
    g_action_map_add_action(map, simple)
    g_object_unref(gpointer(simple))
    return simple
}

/// `GApplication::open`: `void (*)(GApplication *, GFile **, gint, gchar *, gpointer)`.
@discardableResult
func onOpen(_ application: UnsafeMutableRawPointer?, _ action: @escaping ([String]) -> Void) -> gulong {
    let thunk: @convention(c) (gpointer?, UnsafeMutablePointer<OpaquePointer?>?, gint, UnsafePointer<gchar>?, gpointer?) -> Void = { _, files, count, _, data in
        var paths: [String] = []
        for index in 0..<Int(count) {
            guard let file = files?[index], let path = g_file_get_path(file) else { continue }
            paths.append(String(cString: path)); g_free(path)
        }
        (handler(data) as ([String]) -> Void)(paths)
    }
    return connect(application, "open", action, thunk: thunk)
}

/// `GtkGLArea::render`: `gboolean (*)(GtkGLArea *, GdkGLContext *, gpointer)`.
@discardableResult
func onRender(_ area: UnsafeMutableRawPointer?, _ action: @escaping () -> Bool) -> gulong {
    let thunk: @convention(c) (gpointer?, gpointer?, gpointer?) -> gboolean = { _, _, data in
        (handler(data) as () -> Bool)() ? 1 : 0
    }
    return connect(area, "render", action, thunk: thunk)
}

/// `GtkScale::change-value`: `gboolean (*)(GtkRange *, GtkScrollType, gdouble, gpointer)`.
@discardableResult
func onChangeValue(_ range: UnsafeMutableRawPointer?, _ action: @escaping (Double) -> Bool) -> gulong {
    let thunk: @convention(c) (gpointer?, GtkScrollType, gdouble, gpointer?) -> gboolean = { _, _, value, data in
        (handler(data) as (Double) -> Bool)(value) ? 1 : 0
    }
    return connect(range, "change-value", action, thunk: thunk)
}

/// `GtkDropTarget::drop`: `gboolean (*)(GtkDropTarget *, const GValue *, gdouble, gdouble, gpointer)`.
@discardableResult
func onDrop(_ target: UnsafeMutableRawPointer?, _ action: @escaping (UnsafePointer<GValue>?) -> Bool) -> gulong {
    let thunk: @convention(c) (gpointer?, UnsafePointer<GValue>?, gdouble, gdouble, gpointer?) -> gboolean = { _, value, _, _, data in
        (handler(data) as (UnsafePointer<GValue>?) -> Bool)(value) ? 1 : 0
    }
    return connect(target, "drop", action, thunk: thunk)
}

/// `GtkEventControllerMotion::motion`: `void (*)(GtkEventControllerMotion *, gdouble, gdouble, gpointer)`.
@discardableResult
func onMotion(_ controller: UnsafeMutableRawPointer?, _ action: @escaping () -> Void) -> gulong {
    let thunk: @convention(c) (gpointer?, gdouble, gdouble, gpointer?) -> Void = { _, _, _, data in
        (handler(data) as () -> Void)()
    }
    return connect(controller, "motion", action, thunk: thunk)
}

/// A keyboard shortcut on `controller` that runs `action`; returning false lets the key through.
func addShortcut(_ controller: OpaquePointer?, _ trigger: String, _ action: @escaping () -> Bool) {
    let callback: GtkShortcutFunc = { _, _, data in
        (handler(data) as () -> Bool)() ? 1 : 0
    }
    let box = Unmanaged.passRetained(SignalBox(action) as AnyObject).toOpaque()
    let shortcut = gtk_shortcut_new(gtk_shortcut_trigger_parse_string(trigger),
                                    gtk_callback_action_new(callback, box, { data in
                                        guard let data else { return }
                                        Unmanaged<AnyObject>.fromOpaque(data).release()
                                    }))
    gtk_shortcut_controller_add_shortcut(controller, shortcut)
}

/// `GtkGestureClick::pressed` / `released`: `void (*)(GtkGestureClick *, gint, gdouble, gdouble, gpointer)`.
@discardableResult
func onClickGesture(_ gesture: UnsafeMutableRawPointer?, _ signal: String, _ action: @escaping () -> Void) -> gulong {
    let thunk: @convention(c) (gpointer?, gint, gdouble, gdouble, gpointer?) -> Void = { _, _, _, _, data in
        (handler(data) as () -> Void)()
    }
    return connect(gesture, signal, action, thunk: thunk)
}

/// `GtkEventControllerLegacy::event`: `gboolean (*)(GtkEventControllerLegacy *, GdkEvent *, gpointer)`.
/// The action sees every event and returns whether it consumed it.
@discardableResult
func onLegacyEvent(_ controller: UnsafeMutableRawPointer?, _ action: @escaping (OpaquePointer?) -> Bool) -> gulong {
    let thunk: @convention(c) (gpointer?, OpaquePointer?, gpointer?) -> gboolean = { _, event, data in
        (handler(data) as (OpaquePointer?) -> Bool)(event) ? 1 : 0
    }
    return connect(controller, "event", action, thunk: thunk)
}

/// `GtkEventControllerMotion::enter`: `void (*)(GtkEventControllerMotion *, gdouble, gdouble, gpointer)`.
@discardableResult
func onEnter(_ controller: UnsafeMutableRawPointer?, _ action: @escaping () -> Void) -> gulong {
    let thunk: @convention(c) (gpointer?, gdouble, gdouble, gpointer?) -> Void = { _, _, _, data in
        (handler(data) as () -> Void)()
    }
    return connect(controller, "enter", action, thunk: thunk)
}

/// `GtkGestureClick::pressed` with the point pressed, in the widget's coordinates.
@discardableResult
func onClickAt(_ gesture: UnsafeMutableRawPointer?, _ signal: String, _ action: @escaping (Double, Double) -> Void) -> gulong {
    let thunk: @convention(c) (gpointer?, gint, gdouble, gdouble, gpointer?) -> Void = { _, _, x, y, data in
        (handler(data) as (Double, Double) -> Void)(x, y)
    }
    return connect(gesture, signal, action, thunk: thunk)
}

/// `GtkWidget::query-tooltip`: `gboolean (*)(GtkWidget *, gint, gint, gboolean, GtkTooltip *, gpointer)`.
/// The action gets the pointer's x, or nil in keyboard mode, and returns the text to show, or nil for none.
@discardableResult
func onQueryTooltip(_ widget: UnsafeMutableRawPointer?, _ action: @escaping (Double?) -> String?) -> gulong {
    let thunk: @convention(c) (gpointer?, gint, gint, gboolean, OpaquePointer?, gpointer?) -> gboolean = { _, x, _, keyboard, tooltip, data in
        guard let text = (handler(data) as (Double?) -> String?)(keyboard != 0 ? nil : Double(x)) else { return 0 }
        gtk_tooltip_set_text(tooltip, text)
        return 1
    }
    return connect(widget, "query-tooltip", action, thunk: thunk)
}

/// `gtk_drawing_area_set_draw_func`: the action gets the area's cairo context. GTK releases it with the area.
func setDrawFunc(_ area: Widget, _ action: @escaping (OpaquePointer?) -> Void) {
    let draw: GtkDrawingAreaDrawFunc = { _, context, _, _, data in
        (handler(data) as (OpaquePointer?) -> Void)(context)
    }
    let box = Unmanaged.passRetained(SignalBox(action) as AnyObject).toOpaque()
    gtk_drawing_area_set_draw_func(cast(area), draw, box) { data in
        guard let data else { return }
        Unmanaged<AnyObject>.fromOpaque(data).release()
    }
}

/// `GtkEventControllerScroll::scroll`: `gboolean (*)(GtkEventControllerScroll *, gdouble, gdouble, gpointer)`.
/// The action gets the horizontal and vertical deltas and returns whether it handled the scroll.
@discardableResult
func onScroll(_ controller: UnsafeMutableRawPointer?, _ action: @escaping (Double, Double) -> Bool) -> gulong {
    let thunk: @convention(c) (gpointer?, gdouble, gdouble, gpointer?) -> gboolean = { _, dx, dy, data in
        (handler(data) as (Double, Double) -> Bool)(dx, dy) ? 1 : 0
    }
    return connect(controller, "scroll", action, thunk: thunk)
}

/// `GtkGestureDrag::drag-begin`, `drag-update` and `drag-end`: the start point, or the offset from it.
@discardableResult
func onDragPoint(_ gesture: UnsafeMutableRawPointer?, _ signal: String, _ action: @escaping (Double, Double) -> Void) -> gulong {
    let thunk: @convention(c) (gpointer?, gdouble, gdouble, gpointer?) -> Void = { _, x, y, data in
        (handler(data) as (Double, Double) -> Void)(x, y)
    }
    return connect(gesture, signal, action, thunk: thunk)
}

/// `GtkGestureClick::pressed` with the number of presses (2 for a double-click) and the point.
@discardableResult
func onPress(_ gesture: UnsafeMutableRawPointer?, _ action: @escaping (Int, Double, Double) -> Void) -> gulong {
    let thunk: @convention(c) (gpointer?, gint, gdouble, gdouble, gpointer?) -> Void = { _, count, x, y, data in
        (handler(data) as (Int, Double, Double) -> Void)(Int(count), x, y)
    }
    return connect(gesture, "pressed", action, thunk: thunk)
}

/// `GtkEventControllerKey::key-pressed`: the key value and modifiers; returns whether the key was handled.
@discardableResult
func onKeyPressed(_ controller: UnsafeMutableRawPointer?, _ action: @escaping (guint, GdkModifierType) -> Bool) -> gulong {
    let thunk: @convention(c) (gpointer?, guint, guint, GdkModifierType, gpointer?) -> gboolean = { _, key, _, state, data in
        (handler(data) as (guint, GdkModifierType) -> Bool)(key, state) ? 1 : 0
    }
    return connect(controller, "key-pressed", action, thunk: thunk)
}
