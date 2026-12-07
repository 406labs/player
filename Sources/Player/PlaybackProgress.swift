import PlayerPresentation
import SwiftUI

/// Observation tracks `progress.position` only where a view's body reads it, so the
/// reader no longer subscribes on its own. It keeps the call sites' structure intact.
struct PlaybackProgressReader<Content: View>: View {
    let progress: PlaybackProgress
    var enabled = true
    @ViewBuilder var content: () -> Content

    var body: some View { content() }
}
