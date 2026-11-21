import SwiftUI

/// Measure at the pane's full size, then reveal only its occupied space. Keeping
/// the content mounted avoids rebuilding the transcript and waveform on reopen.
struct SubtitlePanePresentation<Content: View>: View {
    @ObservedObject var visibility: HUDVisibility
    let axis: Axis
    var leading = false
    var width: CGFloat = 321
    @ViewBuilder var content: () -> Content

    var body: some View {
        SubtitlePaneRevealLayout(axis: axis, progress: visibility.progress, leading: leading, width: width) {
            content()
                .opacity(visibility.progress)
                .offset(x: axis == .horizontal ? (1 - visibility.progress) * (leading ? -8 : 8) : 0,
                        y: axis == .vertical ? (1 - visibility.progress) * 8 : 0)
        }
        .clipped()
        .allowsHitTesting(visibility.isVisible)
        .disabled(!visibility.isVisible)
        .accessibilityHidden(!visibility.isVisible)
    }
}

/// Unlike a GeometryReader/State measurement, this resolves the drawer's true
/// height in the same layout pass, including the very first opening frame.
private struct SubtitlePaneRevealLayout: Layout {
    let axis: Axis
    let progress: Double
    let leading: Bool
    let width: CGFloat

    private func fullSize(_ proposal: ProposedViewSize, subviews: Subviews) -> CGSize {
        subviews.first?.sizeThatFits(ProposedViewSize(
            width: axis == .horizontal ? width : proposal.width,
            height: axis == .horizontal ? proposal.height : nil)) ?? .zero
    }

    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        let size = fullSize(proposal, subviews: subviews)
        return CGSize(width: axis == .horizontal ? size.width * progress : size.width,
                      height: axis == .vertical ? size.height * progress : size.height)
    }

    func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        let size = fullSize(proposal, subviews: subviews)
        subviews.first?.place(at: CGPoint(x: axis == .horizontal && !leading ? bounds.maxX - size.width : bounds.minX,
                                         y: bounds.minY),
                             proposal: ProposedViewSize(size))
    }
}
