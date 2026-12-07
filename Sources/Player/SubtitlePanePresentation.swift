import SwiftUI
#if canImport(PlayerPresentation)
import PlayerPresentation
#endif

/// Defer unused panes, then retain their state across close/reopen. A fully
/// collapsed pane does not measure its content or rebuild it for parent updates.
struct SubtitlePanePresentation<Content: View>: View {
    let visibility: HUDVisibility
    let axis: Axis
    var leading = false
    var width: CGFloat = 321
    @ViewBuilder var content: () -> Content

    var body: some View {
        SubtitlePaneRevealLayout(axis: axis, progress: visibility.progress, leading: leading, width: width) {
            DeferredPaneContent(suspended: !visibility.isVisible && visibility.progress == 0, content: content)
                .equatable()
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

private struct DeferredPaneContent<Content: View>: View, Equatable {
    let suspended: Bool
    @ViewBuilder var content: () -> Content
    private let mounted = State(initialValue: false)

    static func == (lhs: Self, rhs: Self) -> Bool {
        // Reopening always consumes the latest content. Descendants retain
        // their own observation and state; only hidden parent updates are skipped.
        lhs.suspended && rhs.suspended
    }

    var body: some View {
        if !suspended || mounted.wrappedValue {
            content().onAppear { mounted.wrappedValue = true }
        }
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
        guard progress > 0 else {
            return CGSize(width: axis == .horizontal ? 0 : proposal.width ?? 0,
                          height: axis == .vertical ? 0 : proposal.height ?? 0)
        }
        let size = fullSize(proposal, subviews: subviews)
        return CGSize(width: axis == .horizontal ? size.width * progress : size.width,
                      height: axis == .vertical ? size.height * progress : size.height)
    }

    func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        guard progress > 0 else { return }
        let size = fullSize(proposal, subviews: subviews)
        subviews.first?.place(at: CGPoint(x: axis == .horizontal && !leading ? bounds.maxX - size.width : bounds.minX,
                                         y: bounds.minY),
                             proposal: ProposedViewSize(size))
    }
}
