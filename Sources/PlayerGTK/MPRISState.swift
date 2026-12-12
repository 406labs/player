import Foundation
import PlayerPresentation

/// The MPRIS player properties for one now-playing snapshot, kept free of D-Bus so they can be tested.
/// Position is left out: the specification has clients read it on demand.
struct MPRISState: Equatable {
    enum Value: Equatable {
        case string(String), bool(Bool), double(Double), int64(Int64), objectPath(String)
        case dictionary([String: Value])
    }

    static let noTrack = "/org/mpris/MediaPlayer2/TrackList/NoTrack"

    /// The object path naming the open file; a new one for every open.
    let trackID: String
    let properties: [String: Value]
    private let duration: Double

    /// `media` identifies the open (the model's media session); `artURL` is the captured cover, if any.
    init(snapshot: NowPlayingSession.Snapshot, media: UUID, artURL: URL?) {
        let loaded = snapshot.title != nil
        trackID = loaded ? "/app/player/Player/Track/" + media.uuidString.replacingOccurrences(of: "-", with: "") : Self.noTrack
        duration = loaded ? snapshot.duration : 0
        var metadata: [String: Value] = ["mpris:trackid": .objectPath(trackID)]
        if let title = snapshot.title { metadata["xesam:title"] = .string(title) }
        if duration > 0 { metadata["mpris:length"] = .int64(Self.microseconds(duration)) }
        if loaded, let artURL { metadata["mpris:artUrl"] = .string(artURL.absoluteString) }
        let status = switch snapshot.state {
        case .stopped: "Stopped"
        case .paused: "Paused"
        case .playing: "Playing"
        }
        properties = [
            "PlaybackStatus": .string(status),
            "Metadata": .dictionary(metadata),
            "Volume": .double(snapshot.volume),
            "Rate": .double(1), "MinimumRate": .double(1), "MaximumRate": .double(1),
            "CanPlay": .bool(loaded), "CanPause": .bool(loaded), "CanSeek": .bool(loaded),
            "CanGoNext": .bool(snapshot.canNext), "CanGoPrevious": .bool(snapshot.canPrevious),
            "CanControl": .bool(true)
        ]
    }

    /// The properties whose values differ from `old`, for `PropertiesChanged`.
    func changes(since old: MPRISState) -> [String: Value] {
        properties.filter { old.properties[$0.key] != $0.value }
    }

    /// The time `SetPosition` asks for, or nil when it names another track or falls outside the file.
    func position(for track: String, at microseconds: Int64) -> Double? {
        guard track == trackID, trackID != Self.noTrack, microseconds >= 0 else { return nil }
        let seconds = Self.seconds(microseconds)
        return seconds <= duration ? seconds : nil
    }

    static func microseconds(_ seconds: Double) -> Int64 {
        seconds.isFinite ? Int64((seconds * 1_000_000).rounded()) : 0
    }

    static func seconds(_ microseconds: Int64) -> Double { Double(microseconds) / 1_000_000 }
}
