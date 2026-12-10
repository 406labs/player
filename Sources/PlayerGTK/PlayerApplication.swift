import CAdwaita
import CGtk4
import Foundation

/// The libadwaita application: one window, opened on activation or when files are passed in.
final class PlayerApplication {
    static let id = "app.player.Player"
    let application: UnsafeMutablePointer<AdwApplication>
    private var window: MainWindow?
    private var mpris: MPRISService?

    init() {
        application = adw_application_new(Self.id, GApplicationFlags(rawValue: 1 << 2)) // G_APPLICATION_HANDLES_OPEN
        onSignal(raw(application), "activate") { [unowned self] in self.present(opening: nil) }
        onOpen(raw(application)) { [unowned self] paths in self.present(opening: paths.first) }
        // Save the position before the process exits, however it was asked to quit.
        onSignal(raw(application), "shutdown") { [unowned self] in
            self.mpris?.stop(); self.mpris = nil
            self.window?.shutdown()
        }
        let quit: GSourceFunc = { data in
            g_application_quit(UnsafeMutablePointer<GApplication>(OpaquePointer(data)))
            return 0
        }
        for signal in [SIGTERM, SIGINT] { g_unix_signal_add(signal, quit, gpointer(application)) }
    }

    func run(_ arguments: [String]) -> Int32 {
        var cArguments = arguments.map { strdup($0) }
        defer { cArguments.forEach { free($0) } }
        return cArguments.withUnsafeMutableBufferPointer { buffer in
            g_application_run(cast(application), Int32(buffer.count), buffer.baseAddress)
        }
    }

    private func present(opening path: String?) {
        let window = self.window ?? makeWindow()
        window.present()
        if let path { window.open(URL(fileURLWithPath: path)) }
    }

    private func makeWindow() -> MainWindow {
        let environment = LinuxEnvironment.make(application: application)
        let window = MainWindow(application: application, environment: environment)
        // Services that parent dialogs or name the window need the window itself.
        (environment.displaySleep as? IdleInhibitor)?.window = window
        (environment.filePicker as? LinuxFilePicker)?.window = window
        (environment.revealer as? LinuxFileRevealer)?.window = window
        (environment.windowTitle as? LinuxWindowTitle)?.window = window
        self.window = window
        if let model = window.playerModel {
            let mpris = MPRISService(model: model, raise: { [weak window] in window?.present() },
                                     quit: { [unowned self] in g_application_quit(cast(self.application)) })
            mpris.start()
            self.mpris = mpris
        }
        return window
    }
}
