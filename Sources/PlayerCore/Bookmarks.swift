import Foundation

public struct Bookmark: Codable, Equatable, Sendable {
    public var time: Double
    public var label: String?
    public init(time: Double, label: String? = nil) {
        self.time = time; self.label = Self.cleaned(label)
    }

    /// One short line: subtitle cues and chapter titles can span lines or run long.
    public static func cleaned(_ label: String?) -> String? {
        guard let label else { return nil }
        let line = label.split(whereSeparator: \.isWhitespace).joined(separator: " ")
        guard !line.isEmpty else { return nil }
        return line.count > 80 ? line.prefix(79).trimmingCharacters(in: .whitespaces) + "…" : line
    }
}

/// Time-ordered bookmarks for one media file.
public struct BookmarkList: Equatable, Sendable {
    /// Times closer than this are the same bookmark.
    public static let tolerance = 0.1
    public private(set) var items: [Bookmark] = []

    public enum AddResult: Equatable, Sendable {
        case added(Bookmark)
        /// The existing bookmark, with its label replaced when a new one was supplied.
        case existing(Bookmark, relabeled: Bool)
        case invalid
    }

    public init(_ items: [Bookmark] = []) {
        for item in items where item.time.isFinite && item.time >= 0 {
            guard index(at: item.time) == nil else { continue }
            self.items.append(Bookmark(time: item.time, label: item.label))
        }
        self.items.sort { $0.time < $1.time }
    }

    public var isEmpty: Bool { items.isEmpty }
    public var times: [Double] { items.map(\.time) }

    private func index(at time: Double) -> Int? {
        items.firstIndex { abs($0.time - time) < Self.tolerance }
    }

    /// `explicitLabel` is one the user typed: it replaces the label of an existing bookmark.
    @discardableResult
    public mutating func add(_ time: Double, label: String? = nil, explicitLabel: Bool = false, duration: Double) -> AddResult {
        guard time.isFinite, duration.isFinite, time >= 0, time <= duration else { return .invalid }
        let label = Bookmark.cleaned(label)
        if let index = index(at: time) {
            let relabel = explicitLabel && label != nil && items[index].label != label
            if relabel { items[index].label = label }
            return .existing(items[index], relabeled: relabel)
        }
        let bookmark = Bookmark(time: time, label: label)
        items.append(bookmark)
        items.sort { $0.time < $1.time }
        return .added(bookmark)
    }

    public func nearest(to time: Double, within range: Double) -> Bookmark? {
        guard time.isFinite else { return nil }
        return items.filter { abs($0.time - time) <= range }.min { abs($0.time - time) < abs($1.time - time) }
    }

    @discardableResult
    public mutating func remove(at time: Double) -> Bookmark? {
        guard let index = index(at: time) else { return nil }
        return items.remove(at: index)
    }

    @discardableResult
    public mutating func removeAll() -> [Bookmark] {
        defer { items = [] }
        return items
    }

    /// Put back bookmarks that were removed, keeping any added since.
    public mutating func restore(_ removed: [Bookmark]) {
        self = BookmarkList(items + removed)
    }

    public func next(after time: Double) -> Bookmark? {
        items.first { $0.time > time + Self.tolerance }
    }

    /// The nearest bookmark behind `time`. `visited` is the bookmark navigation
    /// just landed on: for `grace` seconds of playback past it, Previous keeps
    /// going back instead of returning to it again.
    public func previous(before time: Double, visited: Double? = nil, grace: Double = 3) -> Bookmark? {
        items.last { bookmark in
            guard bookmark.time < time - Self.tolerance else { return false }
            if let visited, abs(bookmark.time - visited) < Self.tolerance, time - visited < grace { return false }
            return true
        }
    }

    /// The bookmarks on either side of `time`, for clipping the moment between them.
    public func surrounding(_ time: Double) -> (start: Bookmark, end: Bookmark)? {
        guard let end = items.first(where: { $0.time > time }),
              let start = items.last(where: { $0.time <= time }) else { return nil }
        return (start, end)
    }

    /// Whole seconds hide the difference between bookmarks in the same second.
    public func needsFraction(_ time: Double) -> Bool {
        guard time.isFinite else { return false }
        return items.contains { $0.time != time && $0.time.rounded(.down) == time.rounded(.down) }
    }
}
