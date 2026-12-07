import SwiftUI
import PlayerCore
import PlayerPresentation

struct EpisodeSkipButton: View {
    @Bindable var model: PlayerModel
    var kind: EpisodeSegmentKind
    var body: some View {
        Button { model.skipSegment(kind) } label: {
            Label("Skip \(kind.title)", systemImage: "forward.end.fill")
                .font(.system(size: 12, weight: .semibold)).padding(.horizontal, 12).padding(.vertical, 8)
        }
        .buttonStyle(.plain).foregroundStyle(.white)
        .background(.black.opacity(0.8), in: RoundedRectangle(cornerRadius: 8))
        .overlay(RoundedRectangle(cornerRadius: 8).stroke(.white.opacity(0.25)))
        .help("Skip \(kind.title) (I)")
        .contextMenu { Button("Dismiss this \(kind.rawValue)") { model.dismissSegment(kind) } }
    }
}
