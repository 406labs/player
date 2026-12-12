import CAdwaita
import CEpoxy
import CGtk4
import CMpv
import Foundation
import MPVBridge
import PlayerEngine

/// Whether the current GL context uses EGL (Wayland) or GLX (X11). mpv resolves every GL
/// function through the callback, and the loader differs between the two.
private var glUsesEGL = true

private let resolveGL: player_proc_resolver = { name in
    guard let name else { return nil }
    if glUsesEGL { return unsafeBitCast(epoxy_eglGetProcAddress(name), to: UnsafeMutableRawPointer?.self) }
    return name.withMemoryRebound(to: GLubyte.self, capacity: strlen(name) + 1) {
        unsafeBitCast(epoxy_glXGetProcAddressARB($0), to: UnsafeMutableRawPointer?.self)
    }
}

/// Diagnostics switched on by `PLAYER_RENDER_PROBE`: lines on stderr that headless checks wait for.
enum RenderProbe {
    static let isEnabled = ProcessInfo.processInfo.environment["PLAYER_RENDER_PROBE"] != nil

    static func log(_ line: String) {
        guard isEnabled else { return }
        FileHandle.standardError.write(Data("Player: \(line)\n".utf8))
    }
}

/// Renders mpv into a GtkGLArea. The render context lives from `realize` to `unrealize`,
/// while GTK's GL context is current, and is always freed before the mpv handle.
final class VideoArea {
    let widget: UnsafeMutablePointer<GtkWidget>
    private let engine: MPVEngine
    private var renderer: OpaquePointer?
    /// Set from `PLAYER_RENDER_PROBE` to report the first frame with picture content.
    private let probe = RenderProbe.isEnabled
    private var reportedContent = false
    /// The size of the last frame reported to the probe, and renders since then.
    private var reportedSize = (width: Int32(0), height: Int32(0))
    private var rendersSinceReport = 0
    var onError: ((String) -> Void)?

    init(engine: MPVEngine) {
        self.engine = engine
        widget = gtk_gl_area_new()
        let area: UnsafeMutablePointer<GtkGLArea> = cast(widget)
        gtk_gl_area_set_auto_render(area, 0)
        // mpv renders with desktop OpenGL or OpenGL ES, so take whichever the driver offers.
        // GTK's own minimum versions apply; a fixed version would also be asked of OpenGL ES.
        gtk_gl_area_set_allowed_apis(area, GdkGLAPI(rawValue: GDK_GL_API_GL.rawValue | GDK_GL_API_GLES.rawValue))
        gtk_widget_set_hexpand(widget, 1)
        gtk_widget_set_vexpand(widget, 1)
        engine.validateFrames = probe
        onSignal(raw(widget), "realize") { [unowned self] in self.realize() }
        onSignal(raw(widget), "unrealize") { [unowned self] in self.unrealize() }
        onRender(raw(widget)) { [unowned self] in self.render() }
    }

    deinit { unrealize() }

    private func realize() {
        let area: UnsafeMutablePointer<GtkGLArea> = cast(widget)
        gtk_gl_area_make_current(area)
        if let error = gtk_gl_area_get_error(area) {
            report("Video can't be shown: \(String(cString: error.pointee.message))")
            return
        }
        let display = gtk_widget_get_display(widget)
        let isWayland = g_type_check_instance_is_a(UnsafeMutablePointer<GTypeInstance>(display!),
                                                   gdk_wayland_display_get_type()) != 0
        // GTK 4 uses EGL on X11 as well, unless forced onto GLX; ask the current context.
        glUsesEGL = epoxy_eglGetCurrentContext() != nil
        var error: Int32 = 0
        renderer = player_create_renderer_for_display(
            engine.handle, &error, resolveGL,
            isWayland ? UnsafeMutableRawPointer(gdk_wayland_display_get_wl_display(display)) : nil,
            isWayland ? nil : UnsafeMutableRawPointer(gdk_x11_display_get_xdisplay(display)))
        guard let renderer, error >= 0 else {
            report("Video can't be shown: \(String(cString: mpv_error_string(error)))")
            return
        }
        mpv_render_context_set_update_callback(renderer, { context in
            // mpv calls this from its own threads and forbids mpv calls inside it.
            guard let context else { return }
            let area = Unmanaged<VideoArea>.fromOpaque(context).takeUnretainedValue()
            GLibScheduler.shared.perform { area.queueRender() }
        }, Unmanaged.passUnretained(self).toOpaque())
        if probe {
            let api = gdk_gl_context_get_api(gtk_gl_area_get_context(area)) == GDK_GL_API_GLES ? "gles" : "gl"
            RenderProbe.log("renderer ready (\(api))")
        }
        engine.rendererReady = true
        engine.onRendererReady?()
    }

    /// Reports a failure once GTK has finished realizing and mapping the page: changing widgets
    /// in the middle of that pass trips GTK's map assertion and aborts the app.
    private func report(_ message: String) {
        GLibScheduler.shared.perform { [weak self] in self?.onError?(message) }
    }

    private func queueRender() {
        guard renderer != nil else { return }
        gtk_gl_area_queue_render(cast(widget))
    }

    private func render() -> Bool {
        guard let renderer else { return false }
        let flags = mpv_render_context_update(renderer)
        // Bind the area's own framebuffer; GTK's context is otherwise surfaceless (FBO 0).
        gtk_gl_area_attach_buffers(cast(widget))
        let scale = gtk_widget_get_scale_factor(widget)
        let width = gtk_widget_get_width(widget) * scale, height = gtk_widget_get_height(widget) * scale
        player_render(renderer, width, height)
        if flags & UInt64(MPV_RENDER_UPDATE_FRAME.rawValue) != 0 { engine.renderedFrames += 1 }
        // mpv leaves framebuffer 0 bound; read back from the area's own buffer.
        if probe, !reportedContent { gtk_gl_area_attach_buffers(cast(widget)) }
        if probe, !reportedContent, player_frame_has_content(width, height) != 0 {
            reportedContent = true
            engine.renderedVideo = true
            RenderProbe.log("rendered video")
        }
        if probe, reportedContent { reportFrame(width: width, height: height) }
        return true
    }

    /// Reports how much of the frame is nearly black when its size changes and every 48 renders,
    /// so headless checks can catch a picture the driver corrupted after a resize.
    private func reportFrame(width: Int32, height: Int32) {
        rendersSinceReport += 1
        guard (width, height) != reportedSize || rendersSinceReport >= 48 else { return }
        reportedSize = (width, height); rendersSinceReport = 0
        gtk_gl_area_attach_buffers(cast(widget))
        RenderProbe.log("frame \(width)x\(height) dark \(player_frame_dark_percent(width, height))%")
    }

    private func unrealize() {
        guard let renderer else { return }
        gtk_gl_area_make_current(cast(widget))
        mpv_render_context_set_update_callback(renderer, nil, nil)
        mpv_render_context_free(renderer)
        self.renderer = nil
        engine.rendererReady = false
    }
}
