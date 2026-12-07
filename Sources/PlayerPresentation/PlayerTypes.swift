import Foundation
import PlayerCore

package struct SubtitleTranscriptRow: Identifiable, Equatable {
    package let id: Int
    package let time: Double
    package let text: String
    package init(id: Int, time: Double, text: String) { self.id = id; self.time = time; self.text = text }
}

package struct MediaChapter: Identifiable {
    package let id: Int
    package let title: String
    package let time: Double
    package init(id: Int, title: String, time: Double) { self.id = id; self.title = title; self.time = time }
}

/// A brief on-screen message. `symbol` names an SF Symbol; other platforms map it to their own icons.
package struct PlaybackIndicator {
    package let symbol: String
    package let text: String
    package var progress: Double? = nil
    package var chapterName: String? = nil
    package init(symbol: String, text: String, progress: Double? = nil, chapterName: String? = nil) {
        self.symbol = symbol; self.text = text; self.progress = progress; self.chapterName = chapterName
    }
}

package struct NextFilePrompt: Identifiable {
    package let id = UUID()
    package let current: URL
    package let next: URL
    package init(current: URL, next: URL) { self.current = current; self.next = next }
}

/// A series' authoritative episode list, held while one of its folders is open.
package struct TVmazeEpisodeOrder {
    package let folder: URL
    package let title: String
    package let catalog: EpisodeCatalog
    package init(folder: URL, title: String, catalog: EpisodeCatalog) { self.folder = folder; self.title = title; self.catalog = catalog }
}

package func clockTime(_ seconds: Double) -> String {
    guard seconds.isFinite else { return "0:00" }
    let total = max(0, Int(seconds))
    return total >= 3600 ? String(format: "%d:%02d:%02d", total / 3600, total / 60 % 60, total % 60)
        : String(format: "%d:%02d", total / 60, total % 60)
}

/// A minimal multicast event. Listeners stay registered until their token is cancelled.
package final class Signal {
    private var listeners: [UUID: () -> Void] = [:]
    package init() {}
    package func send() { for listener in listeners.values { listener() } }
    package func subscribe(_ listener: @escaping () -> Void) -> SchedulerToken {
        let id = UUID()
        listeners[id] = listener
        return SchedulerToken { [weak self] in self?.listeners[id] = nil }
    }
}
