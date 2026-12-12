import CAdwaita
import CGtk4
import PlayerPresentation

/// Follows UPower's `OnBattery` on the system bus. Without UPower it reports AC power.
/// GDBus delivers its callbacks on the main context, which runs on the main thread.
final class LinuxPowerSource: PowerSourceService {
    private(set) var isOnACPower: Bool
    /// Called on the main thread when the power source changes.
    var onChange: (() -> Void)?
    /// Returns whether the machine runs on battery, or nil when that is unknown.
    private let readOnBattery: () -> Bool?
    /// The UPower proxy this source follows, when it reads the real bus.
    private var upower: UPower?
    private var handlers: [gulong] = []

    init(readOnBattery: @escaping () -> Bool?) {
        self.readOnBattery = readOnBattery
        isOnACPower = !(readOnBattery() ?? false)
    }

    /// Reads UPower through a proxy created in the background; until it is ready the machine counts as on AC power.
    static func connect() -> LinuxPowerSource {
        let upower = UPower()
        let source = LinuxPowerSource(readOnBattery: { upower.onBattery })
        source.upower = upower
        source.start()
        return source
    }

    func refresh() {
        let connected = !(readOnBattery() ?? false)
        guard connected != isOnACPower else { return }
        isOnACPower = connected
        onChange?()
    }

    /// Follows the proxy's changes, if it was created, and picks up a battery start.
    func proxyReady(_ proxy: UnsafeMutablePointer<GDBusProxy>?) {
        if let proxy {
            let changed: @convention(c) (gpointer?, gpointer?, gpointer?, gpointer?) -> Void = { _, _, _, data in
                Unmanaged<LinuxPowerSource>.fromOpaque(data!).takeUnretainedValue().refresh()
            }
            // UPower restarting clears the cached properties and then reloads them.
            let ownerChanged: @convention(c) (gpointer?, gpointer?, gpointer?) -> Void = { _, _, data in
                Unmanaged<LinuxPowerSource>.fromOpaque(data!).takeUnretainedValue().refresh()
            }
            let me = Unmanaged.passUnretained(self).toOpaque()
            handlers = [
                g_signal_connect_data(gpointer(proxy), "g-properties-changed", unsafeBitCast(changed, to: GCallback.self),
                                      me, nil, GConnectFlags(rawValue: 0)),
                g_signal_connect_data(gpointer(proxy), "notify::g-name-owner", unsafeBitCast(ownerChanged, to: GCallback.self),
                                      me, nil, GConnectFlags(rawValue: 0))
            ]
        }
        refresh()
    }

    private func start() {
        let ready: GAsyncReadyCallback = { _, result, data in
            let source = Unmanaged<LinuxPowerSource>.fromOpaque(data!).takeRetainedValue()
            var error: UnsafeMutablePointer<GError>?
            let proxy = g_dbus_proxy_new_for_bus_finish(result, &error)
            if let error { g_error_free(error) }
            source.upower?.proxy = proxy
            source.proxyReady(proxy)
        }
        g_dbus_proxy_new_for_bus(G_BUS_TYPE_SYSTEM, GDBusProxyFlags(rawValue: 0), nil, UPower.name, UPower.path, UPower.interface,
                                 nil, ready, Unmanaged.passRetained(self).toOpaque())
    }

    deinit {
        if let proxy = upower?.proxy { for id in handlers { g_signal_handler_disconnect(gpointer(proxy), id) } }
    }
}

/// The UPower daemon's proxy and its cached `OnBattery` property.
private final class UPower {
    static let name = "org.freedesktop.UPower"
    static let path = "/org/freedesktop/UPower"
    static let interface = "org.freedesktop.UPower"

    var proxy: UnsafeMutablePointer<GDBusProxy>? {
        didSet { if let oldValue { g_object_unref(gpointer(oldValue)) } }
    }

    /// Nil while the proxy is missing, UPower is not running, or the property is not a boolean.
    var onBattery: Bool? {
        guard let proxy, let value = g_dbus_proxy_get_cached_property(proxy, "OnBattery") else { return nil }
        defer { g_variant_unref(value) }
        guard String(cString: g_variant_get_type_string(value)) == "b" else { return nil }
        return g_variant_get_boolean(value) != 0
    }

    deinit { if let proxy { g_object_unref(gpointer(proxy)) } }
}
