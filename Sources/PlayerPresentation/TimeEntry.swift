import Foundation
import PlayerCore

/// The rules of the jump-to-time and bookmark dialog, shared by each platform's dialog.
package struct TimeEntry: Equatable {
    package enum Mode: Equatable {
        case jump, bookmark
        /// Moves or renames an existing bookmark.
        case edit(Bookmark)
    }

    package let mode: Mode
    /// hh:mm:ss, mm:ss or seconds.
    package var time: String
    package var label = ""

    package init(mode: Mode, position: Double) {
        self.mode = mode
        switch mode {
        case .jump: time = ""
        // Start from the moment on screen: the usual reason to open this is to bookmark near it.
        case .bookmark: time = Self.prefill(position)
        case .edit(let bookmark): time = Self.prefill(bookmark.time); label = bookmark.label ?? ""
        }
    }

    /// The bookmark dialog edits the bookmark the model is editing, if any.
    package init(model: PlayerModel, bookmarking: Bool) {
        self.init(mode: !bookmarking ? .jump : model.editingBookmark.map(Mode.edit) ?? .bookmark, position: model.position)
    }

    package var showsLabel: Bool { mode != .jump }
    package var title: String {
        switch mode { case .jump: "Jump to time"; case .bookmark: "Bookmark a time"; case .edit: "Edit bookmark" }
    }
    package var actionTitle: String {
        switch mode { case .jump: "Jump"; case .bookmark: "Bookmark"; case .edit: "Save" }
    }

    package func seconds(within duration: Double) -> Double? {
        guard let time = PlaybackNavigation.time(time), time <= duration else { return nil }
        return time
    }

    package func error(duration: Double) -> String? {
        seconds(within: duration) == nil ? "Enter a valid time between 0:00 and \(clockTime(duration))." : nil
    }

    /// Jumps or saves the bookmark, or returns why the entry can't be used.
    package func apply(to model: PlayerModel) -> String? {
        guard let seconds = seconds(within: model.duration) else { return error(duration: model.duration) }
        switch mode {
        case .jump: model.seek(seconds); model.save()
        case .bookmark: model.addBookmark(at: seconds, label: label)
        case .edit(let bookmark):
            // An untouched time field keeps the bookmark's exact time.
            let unchanged = time == Self.text(bookmark.time)
            model.editBookmark(bookmark, time: unchanged ? bookmark.time : seconds, label: label)
        }
        return nil
    }

    /// Tenths are enough to land on the same bookmark, and the field stays readable.
    package static func text(_ seconds: Double) -> String {
        let tenths = Int((max(0, seconds) * 10).rounded(.down))
        let whole = tenths / 10, fraction = tenths % 10 == 0 ? "" : ".\(tenths % 10)"
        return (whole >= 3600 ? String(format: "%d:%02d:%02d", whole / 3600, whole / 60 % 60, whole % 60)
                : String(format: "%d:%02d", whole / 60, whole % 60)) + fraction
    }

    private static func prefill(_ seconds: Double) -> String { seconds.isFinite && seconds > 0 ? text(seconds) : "" }
}
