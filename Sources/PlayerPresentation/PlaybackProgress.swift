import Foundation
import PlayerCore

/// The fast playback clock is kept out of Observation on purpose: 0.2-second position
/// updates would otherwise refresh every view that reads the position. Views subscribe
/// to `changed` only while they show the clock.
package final class PlaybackProgress {
    package var position: Double = 0 { didSet { if position != oldValue { changed.send() } } }
    /// Sent after each position change.
    package let changed = Signal()
    package init() {}
}
