import CAdwaita
import CGtk4
import Foundation
import PlayerEngine

/// The single application window.
final class MainWindow {
    let window: UnsafeMutablePointer<GtkWidget>
    private let toolbar: UnsafeMutablePointer<GtkWidget>
    private let engine: MPVEngine?
    private var video: VideoArea?

    init(application: UnsafeMutablePointer<AdwApplication>) {
        window = adw_application_window_new(cast(application))
        gtk_window_set_title(cast(window), "Player")
        gtk_window_set_default_size(cast(window), 960, 600)
        toolbar = adw_toolbar_view_new()
        adw_toolbar_view_add_top_bar(opaque(toolbar), adw_header_bar_new())
        adw_application_window_set_content(cast(window), toolbar)
        // GTK adopts the user's locale at startup; mpv refuses to start unless numbers use "C".
        setlocale(LC_NUMERIC, "C")
        engine = try? MPVEngine(scheduler: GLibScheduler.shared)
        showStatus(engine == nil ? "The playback engine could not start." : "Open a video to start watching.")
    }

    func present() { gtk_window_present(cast(window)) }

    func open(_ url: URL) {
        guard let engine else { return }
        if video == nil {
            let video = VideoArea(engine: engine)
            video.onError = { [weak self] message in self?.showStatus(message) }
            adw_toolbar_view_set_content(opaque(toolbar), video.widget)
            self.video = video
        }
        engine.command(["loadfile", url.path])
        engine.set("pause", "no")
    }

    private func showStatus(_ message: String) {
        let status = adw_status_page_new()
        adw_status_page_set_title(opaque(status), "Player")
        adw_status_page_set_description(opaque(status), message)
        adw_toolbar_view_set_content(opaque(toolbar), status)
    }
}
