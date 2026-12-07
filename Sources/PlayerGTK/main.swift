import CAdwaita
import CGtk4
import CMpv
import Foundation

if CommandLine.arguments.dropFirst().first == "--version" {
    // Also proves the bundled libmpv loads, which packaging checks rely on.
    let api = mpv_client_api_version()
    print("Player (mpv client API \(api >> 16).\(api & 0xffff))")
    exit(0)
}

let app = PlayerApplication()
exit(app.run(CommandLine.arguments))
