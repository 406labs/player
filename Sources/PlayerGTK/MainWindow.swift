import CAdwaita
import CGtk4
import Foundation

/// The single application window.
final class MainWindow {
    let window: UnsafeMutablePointer<GtkWidget>

    init(application: UnsafeMutablePointer<AdwApplication>) {
        window = adw_application_window_new(cast(application))
        gtk_window_set_title(cast(window), "Player")
        gtk_window_set_default_size(cast(window), 960, 600)
        let toolbar = adw_toolbar_view_new()
        adw_toolbar_view_add_top_bar(opaque(toolbar), adw_header_bar_new())
        let status = adw_status_page_new()
        adw_status_page_set_title(opaque(status), "Player")
        adw_status_page_set_description(opaque(status), "Open a video to start watching.")
        adw_toolbar_view_set_content(opaque(toolbar), status)
        adw_application_window_set_content(cast(window), toolbar)
    }

    func present() { gtk_window_present(cast(window)) }

    func open(_ url: URL) {}
}
