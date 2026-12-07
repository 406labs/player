import CAdwaita
import CGtk4
import Foundation

/// The libadwaita application: one window, opened on activation or when files are passed in.
final class PlayerApplication {
    static let id = "app.player.Player"
    let application: UnsafeMutablePointer<AdwApplication>
    private var window: MainWindow?

    init() {
        application = adw_application_new(Self.id, GApplicationFlags(rawValue: 1 << 2)) // G_APPLICATION_HANDLES_OPEN
        onSignal(raw(application), "activate") { [unowned self] in self.present(opening: nil) }
        onOpen(raw(application)) { [unowned self] paths in self.present(opening: paths.first) }
    }

    func run(_ arguments: [String]) -> Int32 {
        var cArguments = arguments.map { strdup($0) }
        defer { cArguments.forEach { free($0) } }
        return cArguments.withUnsafeMutableBufferPointer { buffer in
            g_application_run(cast(application), Int32(buffer.count), buffer.baseAddress)
        }
    }

    private func present(opening path: String?) {
        let window = self.window ?? MainWindow(application: application)
        self.window = window
        window.present()
        if let path { window.open(URL(fileURLWithPath: path)) }
    }
}
