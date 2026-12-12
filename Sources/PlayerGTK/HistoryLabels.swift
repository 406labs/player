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

    /// The count beside the history heading: every file, or the matches out of every file while searching.
    static func heading(total: Int, matches: Int, searching: Bool) -> String {
        searching ? "\(matches) of \(total) files" : fileCount(total)
    }

    /// `path` with the home folder written as "~".
    static func abbreviated(_ path: String, home: String = FileManager.default.homeDirectoryForCurrentUser.path) -> String {
        guard !home.isEmpty, home != "/", path == home || path.hasPrefix(home + "/") else { return path }
        return "~" + path.dropFirst(home.count)
    }

    static func bookmarks(_ count: Int) -> String { count == 1 ? "1 bookmark" : "\(count) bookmarks" }

    /// "Today", "Yesterday", or the date written out, such as "March 3, 2026".
    static func dayTitle(_ date: Date, now: Date = Date(), calendar: Calendar = .current, locale: Locale = .current) -> String {
        if calendar.isDate(date, inSameDayAs: now) { return "Today" }
        if let yesterday = calendar.date(byAdding: .day, value: -1, to: now), calendar.isDate(date, inSameDayAs: yesterday) {
            return "Yesterday"
        }
        let formatter = DateFormatter()
        formatter.calendar = calendar
        formatter.timeZone = calendar.timeZone
        formatter.locale = locale
        formatter.setLocalizedDateFormatFromTemplate("MMMMdyyyy")
        return formatter.string(from: date)
    }

    /// What the episode list says instead of rows, or nil when it has rows to show.
    static func episodeListMessage(for episodes: [URL]) -> String? {
        episodes.isEmpty ? "No matching episodes" : nil
    }
}

/// What a history card shows for its folder's last-played file. The wording matches the Mac card.
struct HistoryCardState {
    let show: String
    let episode: String
    /// When the file was last played.
    let date: String
    /// "18:30 / 42:00", or the position alone when the duration is unknown.
    let time: String
    /// How far the progress bar is filled, or nil when the duration is unknown.
    let fraction: Double?
    /// "Finished", "N% watched", or nil when the duration is unknown.
    let completion: String?
    let bookmarkCount: Int
    let playLabel: String
    let playIcon: String
    let playTooltip: String

    init(entry: PlaybackHistoryEntry, now: Date = Date(), calendar: Calendar = .current, locale: Locale = .current) {
        (show, episode) = entry.cardTitle
        date = HistoryLabels.dayTitle(entry.lastPlayed, now: now, calendar: calendar, locale: locale)
        let known = entry.duration > 0
        time = known ? "\(clockTime(entry.position)) / \(clockTime(entry.duration))" : clockTime(entry.position)
        fraction = known ? min(1, max(0, entry.position / entry.duration)) : nil
        completion = entry.isFinished ? "Finished" : known ? "\(entry.percent)% watched" : nil
        bookmarkCount = entry.bookmarkCount ?? 0
        playLabel = entry.isFinished ? "Play Next File" : "Continue Watching"
        playIcon = entry.isFinished ? "media-skip-forward-symbolic" : "media-playback-start-symbolic"
        playTooltip = entry.isFinished ? "Play the file after \(entry.url.lastPathComponent)" : "Resume \(entry.url.lastPathComponent)"
    }
}

/// What one file row under a history card shows: a folder file with its saved record,
/// a history entry, or both. The wording matches the Mac rows.
struct HistoryFileRowState {
    enum Icon: Equatable {
        case unavailable, finished, started, unplayed

        /// Nil leaves the icon slot empty.
        var name: String? {
            switch self {
            case .unavailable: "action-unavailable-symbolic"
            case .finished: "object-select-symbolic"
            case .started: "media-playback-start-symbolic"
            case .unplayed: nil
            }
        }
    }

    let url: URL
    let title: String
    let available: Bool
    /// The folder's last-played file.
    let latest: Bool
    /// "Play again", "Continue" or "Play".
    let action: String
    let icon: Icon
    /// "Unavailable", "50%", a position, the day it was last played, "Watched", or nil for nothing.
    let status: String?
    /// The progress bar beside the status, shown only part way through a file of known length.
    let fraction: Double?
    let bookmarks: [Bookmark]
    let bookmarkCount: Int

    init(url: URL, entry: PlaybackHistoryEntry?, record: PlaybackRecord?, lastPlayed: PlaybackHistoryEntry,
         now: Date = Date(), calendar: Calendar = .current, locale: Locale = .current) {
        self.url = url
        title = PlaybackHistoryEntry.fileTitle(url, inShow: lastPlayed.cardTitle.show)
        available = entry?.isAvailable ?? true
        latest = entry?.id == lastPlayed.id
        let position = entry?.position ?? record?.position ?? 0
        let duration = entry?.duration ?? record?.duration ?? 0
        let percent = WatchProgress.percent(position: position, duration: duration) ?? 0
        let finished = percent == 100
        let started = position >= 1 && !finished
        action = finished ? "Play again" : position >= 1 ? "Continue" : "Play"
        icon = !available ? .unavailable : finished ? .finished : position >= 1 ? .started : .unplayed
        bookmarks = record?.bookmarks ?? []
        bookmarkCount = record == nil ? entry?.bookmarkCount ?? 0 : bookmarks.count
        fraction = available && started && duration > 0 ? min(1, position / duration) : nil
        if !available { status = "Unavailable" }
        else if started { status = duration > 0 ? "\(percent)%" : clockTime(position) }
        else if let entry { status = HistoryLabels.dayTitle(entry.lastPlayed, now: now, calendar: calendar, locale: locale) }
        else if finished { status = "Watched" }
        else { status = nil }
    }

    var tooltip: String { available ? "\(action) · \(url.lastPathComponent)" : "File unavailable · \(url.path)" }

    var accessibleLabel: String { "\(action) \(url.deletingPathExtension().lastPathComponent)" }

    /// The "Open at Bookmark" entries, in time order: the time, then the bookmark's label when it has one.
    var bookmarkItems: [(time: Double, title: String)] {
        bookmarks.sorted { $0.time < $1.time }.map { bookmark in
            (bookmark.time, bookmark.label.map { "\(clockTime(bookmark.time))  \($0)" } ?? clockTime(bookmark.time))
        }
    }
}
