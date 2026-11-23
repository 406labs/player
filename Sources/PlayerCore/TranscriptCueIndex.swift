import Foundation

/// Transcript focus follows the latest adjusted cue start, including through
/// gaps. Shifts can reorder starts, so index adjusted times rather than IDs.
public struct TranscriptCueIndex {
    public struct Focus: Equatable {
        public var ids: Set<Int> = []
        public var currentID: Int?
    }
    private struct Entry {
        let time: Double
        var focus: Focus
        var originalStart: Double
    }
    private var entries: [Entry] = []

    public init(cues: [SubtitleCue] = [], sync: SubtitleSync = SubtitleSync()) {
        guard sync.rate > 0 else { return }
        var groups: [Double: Entry] = [:]
        for cue in cues {
            let time = sync.videoTime(for: cue.start)
            guard !time.isNaN else { continue }
            if var entry = groups[time] {
                entry.focus.ids.insert(cue.id)
                if cue.start > entry.originalStart {
                    entry.originalStart = cue.start; entry.focus.currentID = cue.id
                }
                groups[time] = entry
            } else {
                groups[time] = Entry(time: time, focus: Focus(ids: [cue.id], currentID: cue.id), originalStart: cue.start)
            }
        }
        entries = groups.values.sorted { $0.time < $1.time }
    }

    public func focus(at videoTime: Double) -> Focus {
        guard videoTime.isFinite else { return Focus() }
        var lower = 0, upper = entries.count
        while lower < upper {
            let middle = lower + (upper - lower) / 2
            if entries[middle].time <= videoTime { lower = middle + 1 }
            else { upper = middle }
        }
        return lower == 0 ? Focus() : entries[lower - 1].focus
    }
}
