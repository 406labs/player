import Foundation
import Observation

/// The fast playback clock is separate from file, settings and pane state,
/// so 0.2-second position updates only refresh the views that show the position.
@Observable
package final class PlaybackProgress {
    package var position: Double = 0
    package init() {}
}
