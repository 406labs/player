import CEpoxy
import CGtk4

/// Finds out whether GTK's OpenGL driver is Mesa's llvmpipe, whose rasterizer breaks the picture
/// with mpv's High Quality options. The video area uses the same driver as this probe.
enum SoftwareRenderer {
    static func isLlvmpipe(_ renderer: String) -> Bool { renderer.lowercased().contains("llvmpipe") }

    /// Reads the renderer name from a throwaway context on the default display; any failure,
    /// including no OpenGL at all, counts as not llvmpipe.
    static func probe() -> Bool {
        guard let display = gdk_display_get_default() else { return false }
        var error: UnsafeMutablePointer<GError>?
        guard let context = gdk_display_create_gl_context(display, &error) else {
            if let error { g_error_free(error) }
            return false
        }
        defer {
            gdk_gl_context_clear_current()
            g_object_unref(gpointer(context))
        }
        guard gdk_gl_context_realize(context, &error) != 0 else {
            if let error { g_error_free(error) }
            return false
        }
        gdk_gl_context_make_current(context)
        guard let name = epoxy_glGetString(GLenum(GL_RENDERER)) else { return false }
        return isLlvmpipe(String(cString: name))
    }
}
