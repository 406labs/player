import Foundation
import PlayerCore
import PlayerPresentation

/// What one row of the episode sidebar shows, worked out without GTK so it can be tested.
/// The wording matches the Mac sidebar.
struct EpisodeRowState: Equatable {
    enum Icon: Equatable {
        case playing, paused, watched, unwatched

        var name: String {
            switch self {
            case .playing: "media-playback-start-symbolic"
            case .paused: "media-playback-pause-symbolic"
            case .watched: "object-select-symbolic"
            case .unwatched: "media-playback-start-symbolic"
            }
        }
    }

    let url: URL
    let title: String
    /// The file that is playing.
    let current: Bool
    /// 0 when the episode has no progress yet.
    let percent: Int
    let finished: Bool
    /// "Watched", "12:00 / 40:00" or "Not started".
    let status: String
    let icon: Icon

    /// `live` is the player's position and duration once the playing file has loaded; it only applies
    /// to the playing row, whose saved record lags behind playback.
    init(url: URL, playing: URL?, record: PlaybackRecord?, live: (position: Double, duration: Double)? = nil,
         paused: Bool = false) {
        self.url = url
        title = url.deletingPathExtension().lastPathComponent
        current = url == playing
        let record = record ?? PlaybackRecord()
        let progress = current ? live ?? (record.position, record.duration) : (record.position, record.duration)
        percent = WatchProgress.percent(position: progress.0, duration: progress.1) ?? 0
        finished = percent == 100
        status = finished ? "Watched"
            : percent > 0 ? "\(clockTime(progress.0)) / \(clockTime(progress.1))" : "Not started"
        icon = current ? (paused ? .paused : .playing) : finished ? .watched : .unwatched
    }

    /// The status line under the title.
    var detail: String { current ? "Current · \(status)" : status }

    var accessibleLabel: String { "\(title), \(current ? "current episode, " : "")\(status)" }

    var tooltip: String {
        url.lastPathComponent + (current ? " · Current episode" : finished ? " · Play again" : percent > 0 ? " · Resume playback" : " · Play")
    }
}

enum HistoryLabels {
    static func fileCount(_ count: Int) -> String { count == 1 ? "1 file" : "\(count) files" }

    /// What the episode list says instead of rows, or nil when it has rows to show.
    static func episodeListMessage(for episodes: [URL]) -> String? {
        episodes.isEmpty ? "No matching episodes" : nil
    }
}
