import CGtk4
import Foundation
import Testing
import PlayerCore
import PlayerPresentation
@testable import PlayerGTK

/// Runs only on the private session bus `scripts/test-linux.sh` starts, never on the desktop's.
private let privateBus: Bool = {
    guard ProcessInfo.processInfo.environment["PLAYER_PRIVATE_SESSION_BUS"] != nil,
          let address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nil, nil) else { return false }
    g_free(address)
    return true
}()

/// Drains the default GLib main context until `done` holds or the time runs out.
private func pump(until done: () -> Bool, timeout: TimeInterval = 5) {
    let deadline = Date().addingTimeInterval(timeout)
    while !done() && Date() < deadline {
        while g_main_context_iteration(nil, 0) != 0 {}
        usleep(1_000)
    }
}

/// A separate bus connection standing in for a media-controls client such as the GNOME panel.
private final class Client {
    final class Box<T> { var value: T; init(_ value: T) { self.value = value } }
    let connection: OpaquePointer
    private(set) var signals: [(member: String, parameters: OpaquePointer)] = []
    private var subscription: guint = 0

    init() throws {
        let address = try #require(g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nil, nil))
        defer { g_free(address) }
        // G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION
        let flags = GDBusConnectionFlags(rawValue: 1 << 0 | 1 << 3)
        connection = try #require(g_dbus_connection_new_for_address_sync(address, flags, nil, nil, nil))
        let received: GDBusSignalCallback = { _, _, _, _, member, parameters, data in
            let client = Unmanaged<Client>.fromOpaque(data!).takeUnretainedValue()
            client.signals.append((String(cString: member!), g_variant_ref(parameters)))
        }
        subscription = g_dbus_connection_signal_subscribe(connection, nil, nil, nil, MPRISService.objectPath, nil,
                                                          GDBusSignalFlags(rawValue: 0), received,
                                                          Unmanaged.passUnretained(self).toOpaque(), nil)
    }

    deinit {
        g_dbus_connection_signal_unsubscribe(connection, subscription)
        signals.forEach { g_variant_unref($0.parameters) }
        g_object_unref(gpointer(connection))
    }

    /// Calls a method on Player and waits for the reply, letting the service run meanwhile.
    @discardableResult
    func call(_ interface: String, _ method: String, _ parameters: OpaquePointer? = nil) -> OpaquePointer? {
        let reply = Box<OpaquePointer?>(nil), finished = Box(false)
        let context = Unmanaged.passRetained(Box((reply, finished))).toOpaque()
        let done: GAsyncReadyCallback = { source, result, data in
            let box = Unmanaged<Box<(Box<OpaquePointer?>, Box<Bool>)>>.fromOpaque(data!).takeRetainedValue()
            box.value.0.value = g_dbus_connection_call_finish(OpaquePointer(source), result, nil)
            box.value.1.value = true
        }
        g_dbus_connection_call(connection, MPRISService.busName, MPRISService.objectPath, interface, method, parameters,
                               nil, GDBusCallFlags(rawValue: 0), 2_000, nil, done, context)
        pump { finished.value }
        return reply.value
    }

    /// Reads a property, unwrapped from its variant.
    func property(_ interface: String, _ name: String) -> OpaquePointer? {
        var items = [g_variant_new_string(interface), g_variant_new_string(name)]
        let arguments = items.withUnsafeMutableBufferPointer { g_variant_new_tuple($0.baseAddress, gsize($0.count)) }
        guard let reply = call("org.freedesktop.DBus.Properties", "Get", arguments) else { return nil }
        defer { g_variant_unref(reply) }
        let boxed = g_variant_get_child_value(reply, 0); defer { g_variant_unref(boxed) }
        return g_variant_get_variant(boxed)
    }

    func string(_ interface: String, _ name: String) -> String? {
        property(interface, name).map { value in
            defer { g_variant_unref(value) }
            return String(cString: g_variant_get_string(value, nil))
        }
    }

    func signals(named member: String) -> [OpaquePointer] { signals.filter { $0.member == member }.map(\.parameters) }
}

// Nested in the scheduler suite, which is serialized, so the two never pump the main loop at once.
extension GLibSchedulerTests {
    @Suite(.serialized, .enabled(if: privateBus, "needs the private session bus scripts/test-linux.sh starts"))
    struct MPRISBusTests {
        private func start(_ harness: ModelHarness, raised: (() -> Void)? = nil) throws -> MPRISService {
            let service = MPRISService(model: harness.model, raise: { raised?() }, quit: {})
            var owned = false
            service.onNameAcquired = { owned = true }
            service.start()
            pump { owned }
            try #require(owned)
            return service
        }

        @Test func playerIsOnTheBusAsPlayerAndReportsStoppedWithNothingLoaded() throws {
            let harness = try ModelHarness(scheduler: GLibScheduler.shared)
            let service = try start(harness)
            defer { service.stop() }
            let client = try Client()
            #expect(client.string(MPRISService.rootInterface, "Identity") == "Player")
            #expect(client.string(MPRISService.rootInterface, "DesktopEntry") == "app.player.Player")
            #expect(client.string(MPRISService.playerInterface, "PlaybackStatus") == "Stopped")
        }

        @Test func raiseBringsTheWindowForward() throws {
            let harness = try ModelHarness(scheduler: GLibScheduler.shared)
            var raised = false
            let service = try start(harness) { raised = true }
            defer { service.stop() }
            try Client().call(MPRISService.rootInterface, "Raise")
            #expect(raised)
        }

        @Test func seekingByAnOffsetMovesPlaybackAndAnnouncesTheNewPosition() throws {
            let harness = try ModelHarness(scheduler: GLibScheduler.shared)
            try harness.play("Show 01.mkv")
            harness.model.seek(600, showFeedback: false)
            let service = try start(harness)
            defer { service.stop() }
            let client = try Client()
            pump(until: { false }, timeout: 0.05)
            var offset = [g_variant_new_int64(30_000_000)]
            client.call(MPRISService.playerInterface, "Seek",
                        offset.withUnsafeMutableBufferPointer { g_variant_new_tuple($0.baseAddress, 1) })
            pump { !client.signals(named: "Seeked").isEmpty }
            #expect(harness.model.position == 630)
            let seeked = try #require(client.signals(named: "Seeked").last)
            let position = g_variant_get_child_value(seeked, 0); defer { g_variant_unref(position) }
            #expect(g_variant_get_int64(position) == 630_000_000)
        }

        @Test func playPauseFlipsPlaybackAndAnnouncesTheNewStatus() throws {
            let harness = try ModelHarness(scheduler: GLibScheduler.shared)
            try harness.play("Show 01.mkv")
            let service = try start(harness)
            defer { service.stop() }
            let client = try Client()
            pump(until: { false }, timeout: 0.05)
            #expect(!harness.model.paused)
            client.call(MPRISService.playerInterface, "PlayPause")
            pump { !client.signals(named: "PropertiesChanged").isEmpty }
            #expect(harness.model.paused)
            let changed = try #require(client.signals(named: "PropertiesChanged").last)
            let properties = g_variant_get_child_value(changed, 1); defer { g_variant_unref(properties) }
            let status = try #require(g_variant_lookup_value(properties, "PlaybackStatus", nil))
            defer { g_variant_unref(status) }
            #expect(String(cString: g_variant_get_string(status, nil)) == "Paused")
        }
    }
}
