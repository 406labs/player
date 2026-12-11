import CAdwaita
import CGtk4
import Foundation
import PlayerCore
import PlayerPresentation

/// Player on the session bus as an MPRIS media player, so the GNOME panel, media keys
/// and tools such as playerctl show and drive it through the shared now-playing session.
final class MPRISService {
    static let busName = "org.mpris.MediaPlayer2." + PlayerApplication.id
    static let objectPath = "/org/mpris/MediaPlayer2"
    static let rootInterface = "org.mpris.MediaPlayer2"
    static let playerInterface = "org.mpris.MediaPlayer2.Player"

    /// Fires once the bus name is owned.
    var onNameAcquired: (() -> Void)?

    private let model: PlayerModel
    private let session: NowPlayingSession
    private let cover: CoverArt
    private let raise: () -> Void
    private let quit: () -> Void
    private var published: MPRISState
    private var tokens: [SchedulerToken] = []
    private var owner: guint = 0
    private var connection: OpaquePointer?
    private var registrations: [guint] = []

    init(model: PlayerModel, raise: @escaping () -> Void, quit: @escaping () -> Void) {
        self.model = model; self.raise = raise; self.quit = quit
        session = NowPlayingSession(model: model)
        let caches = model.environment.storage.episodeCache.deletingLastPathComponent()
        cover = CoverArt(engine: model.engine, scheduler: model.environment.scheduler,
                         directory: caches.appendingPathComponent("Covers", isDirectory: true))
        published = MPRISState(snapshot: session.snapshot, media: model.mediaSession, artURL: nil)
    }

    /// Owns the bus name; the interfaces are registered once the bus connection is up.
    func start() {
        guard owner == 0 else { return }
        tokens = [
            session.changed.subscribe { [unowned self] in
                let snapshot = session.snapshot
                followCover(snapshot); publish(snapshot)
            },
            session.seeked.subscribe { [unowned self] in announceSeek() }
        ]
        cover.onChange = { [unowned self] in publish() }
        // Property reads answer from the published state, so bring it up to date before anyone can ask.
        publish()
        let acquired: GBusAcquiredCallback = { connection, _, data in
            MPRISService.from(data).register(on: connection)
        }
        let named: GBusNameAcquiredCallback = { _, _, data in
            MPRISService.from(data).onNameAcquired?()
        }
        owner = g_bus_own_name(G_BUS_TYPE_SESSION, Self.busName, GBusNameOwnerFlags(rawValue: 0),
                               acquired, named, nil, Unmanaged.passUnretained(self).toOpaque(), nil)
    }

    /// Leaves the bus and stops following the model.
    func stop() {
        if let connection {
            for id in registrations { g_dbus_connection_unregister_object(connection, id) }
            g_object_unref(gpointer(connection))
        }
        registrations = []; connection = nil
        if owner != 0 { g_bus_unown_name(owner); owner = 0 }
        tokens.forEach { $0.cancel() }; tokens = []
        cover.onChange = nil
        cover.stop()
        session.stop()
    }

    private static func from(_ data: gpointer?) -> MPRISService {
        Unmanaged<MPRISService>.fromOpaque(data!).takeUnretainedValue()
    }

    // MARK: - Registration

    private static let introspection: UnsafeMutablePointer<GDBusNodeInfo> = {
        let properties = ["CanGoNext", "CanGoPrevious", "CanPlay", "CanPause", "CanSeek", "CanControl"]
            .map { "<property name='\($0)' type='b' access='read'/>" }.joined()
        let xml = """
        <node>
          <interface name='\(rootInterface)'>
            <method name='Raise'/><method name='Quit'/>
            <property name='CanQuit' type='b' access='read'/>
            <property name='CanRaise' type='b' access='read'/>
            <property name='HasTrackList' type='b' access='read'/>
            <property name='Identity' type='s' access='read'/>
            <property name='DesktopEntry' type='s' access='read'/>
            <property name='SupportedUriSchemes' type='as' access='read'/>
            <property name='SupportedMimeTypes' type='as' access='read'/>
          </interface>
          <interface name='\(playerInterface)'>
            <method name='Next'/><method name='Previous'/><method name='Pause'/>
            <method name='PlayPause'/><method name='Stop'/><method name='Play'/>
            <method name='Seek'><arg name='Offset' type='x' direction='in'/></method>
            <method name='SetPosition'>
              <arg name='TrackId' type='o' direction='in'/><arg name='Position' type='x' direction='in'/>
            </method>
            <method name='OpenUri'><arg name='Uri' type='s' direction='in'/></method>
            <signal name='Seeked'><arg name='Position' type='x'/></signal>
            <property name='PlaybackStatus' type='s' access='read'/>
            <property name='Rate' type='d' access='readwrite'/>
            <property name='Metadata' type='a{sv}' access='read'/>
            <property name='Volume' type='d' access='readwrite'/>
            <property name='Position' type='x' access='read'/>
            <property name='MinimumRate' type='d' access='read'/>
            <property name='MaximumRate' type='d' access='read'/>
            \(properties)
          </interface>
        </node>
        """
        return g_dbus_node_info_new_for_xml(xml, nil)!
    }()

    private static let methodCall: GDBusInterfaceMethodCallFunc = { _, _, _, interface, method, parameters, invocation, data in
        MPRISService.from(data).call(String(cString: method!), parameters, invocation)
    }

    private static let getProperty: GDBusInterfaceGetPropertyFunc = { _, _, _, interface, name, _, data in
        MPRISService.from(data).property(String(cString: interface!), String(cString: name!))
    }

    private static let setProperty: GDBusInterfaceSetPropertyFunc = { _, _, _, _, name, value, _, data in
        MPRISService.from(data).set(String(cString: name!), value)
        return 1
    }

    private static let vtable: UnsafeMutablePointer<GDBusInterfaceVTable> = {
        let table = UnsafeMutablePointer<GDBusInterfaceVTable>.allocate(capacity: 1)
        table.initialize(to: GDBusInterfaceVTable())
        table.pointee.method_call = methodCall
        table.pointee.get_property = getProperty
        table.pointee.set_property = setProperty
        return table
    }()

    private func register(on connection: OpaquePointer?) {
        guard let connection, self.connection == nil else { return }
        self.connection = OpaquePointer(g_object_ref(gpointer(connection)))
        for name in [Self.rootInterface, Self.playerInterface] {
            let interface = g_dbus_node_info_lookup_interface(Self.introspection, name)
            let id = g_dbus_connection_register_object(connection, Self.objectPath, interface, Self.vtable,
                                                       Unmanaged.passUnretained(self).toOpaque(), nil, nil)
            if id != 0 { registrations.append(id) }
        }
    }

    // MARK: - Calls and properties

    private func state(_ snapshot: NowPlayingSession.Snapshot) -> MPRISState {
        MPRISState(snapshot: snapshot, media: model.mediaSession, artURL: cover.url)
    }

    private func call(_ method: String, _ parameters: OpaquePointer?, _ invocation: OpaquePointer?) {
        func argument(_ index: Int) -> OpaquePointer { g_variant_get_child_value(parameters, gsize(index)) }
        switch method {
        case "Raise": raise()
        case "Quit": break
        case "Play": session.perform(.play)
        // Stop pauses, as the macOS pause command does.
        case "Pause", "Stop": session.perform(.pause)
        case "PlayPause": session.perform(.toggle)
        case "Previous": session.perform(.previous)
        case "Next": session.perform(.next)
        case "Seek":
            let offset = argument(0); defer { g_variant_unref(offset) }
            session.seek(by: MPRISState.seconds(Int64(g_variant_get_int64(offset))))
        case "SetPosition":
            let track = argument(0), position = argument(1)
            defer { g_variant_unref(track); g_variant_unref(position) }
            if let seconds = state(session.snapshot).position(for: String(cString: g_variant_get_string(track, nil)),
                                            at: Int64(g_variant_get_int64(position))) {
                session.setPosition(seconds)
            }
        default:
            g_dbus_method_invocation_return_dbus_error(invocation, "org.freedesktop.DBus.Error.NotSupported",
                                                       "Player opens files from its own window.")
            return
        }
        g_dbus_method_invocation_return_value(invocation, nil)
        // Quit after replying; the normal shutdown saves progress.
        if method == "Quit" { quit() }
    }

    private func property(_ interface: String, _ name: String) -> OpaquePointer? {
        if interface == Self.rootInterface {
            switch name {
            case "CanQuit", "CanRaise": return g_variant_new_boolean(1)
            case "HasTrackList": return g_variant_new_boolean(0)
            case "Identity": return g_variant_new_string("Player")
            case "DesktopEntry": return g_variant_new_string(PlayerApplication.id)
            default: return g_variant_new_strv(nil, 0)
            }
        }
        // The snapshot's position: the model's while a file is loaded, otherwise 0.
        if name == "Position" {
            let position = model.loaded && model.media != nil ? model.position : 0
            return g_variant_new_int64(gint64(MPRISState.microseconds(position)))
        }
        // Everything else changes only through `publish()`, which runs on every session and cover change.
        return published.properties[name].map(Self.variant)
    }

    private func set(_ name: String, _ value: OpaquePointer?) {
        // Rate stays 1.0; only volume is settable.
        guard name == "Volume" else { return }
        session.setVolume(g_variant_get_double(value))
    }

    // MARK: - Announcements

    private func followCover(_ snapshot: NowPlayingSession.Snapshot) {
        cover.follow(media: snapshot.title == nil ? nil : model.mediaSession,
                     hasVideo: snapshot.hasVideo, resumed: snapshot.position > 0)
    }

    private func publish(_ snapshot: NowPlayingSession.Snapshot? = nil) {
        let current = state(snapshot ?? session.snapshot)
        let changes = current.changes(since: published)
        published = current
        guard let connection, !changes.isEmpty else { return }
        let parameters = Self.tuple([g_variant_new_string(Self.playerInterface),
                                     Self.dictionary(changes.mapValues(Self.variant)),
                                     g_variant_new_strv(nil, 0)])
        g_dbus_connection_emit_signal(connection, nil, Self.objectPath, "org.freedesktop.DBus.Properties",
                                      "PropertiesChanged", parameters, nil)
    }

    private func announceSeek() {
        let snapshot = session.snapshot
        guard let connection, snapshot.title != nil else { return }
        let parameters = Self.tuple([g_variant_new_int64(gint64(MPRISState.microseconds(snapshot.position)))])
        g_dbus_connection_emit_signal(connection, nil, Self.objectPath, Self.playerInterface, "Seeked", parameters, nil)
    }

    // MARK: - GVariant

    static func variant(_ value: MPRISState.Value) -> OpaquePointer {
        switch value {
        case .string(let string): return g_variant_new_string(string)
        case .bool(let flag): return g_variant_new_boolean(flag ? 1 : 0)
        case .double(let number): return g_variant_new_double(number)
        case .int64(let number): return g_variant_new_int64(gint64(number))
        case .objectPath(let path): return g_variant_new_object_path(path)
        case .dictionary(let entries): return dictionary(entries.mapValues(variant))
        }
    }

    /// An `a{sv}` dictionary; it takes ownership of the floating values.
    private static func dictionary(_ entries: [String: OpaquePointer]) -> OpaquePointer {
        var children: [OpaquePointer?] = entries.sorted { $0.key < $1.key }.map {
            g_variant_new_dict_entry(g_variant_new_string($0.key), g_variant_new_variant($0.value))
        }
        let type = g_variant_type_new("{sv}"); defer { g_variant_type_free(type) }
        return children.withUnsafeMutableBufferPointer { g_variant_new_array(type, $0.baseAddress, gsize($0.count)) }
    }

    private static func tuple(_ items: [OpaquePointer?]) -> OpaquePointer {
        var items = items
        return items.withUnsafeMutableBufferPointer { g_variant_new_tuple($0.baseAddress, gsize($0.count)) }
    }
}
