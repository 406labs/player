import AppKit
import SwiftUI

final class Counts { var builds = 0; var measures = 0; var creates = 0; var lastValue = -1 }
final class Inputs: ObservableObject { @Published var value = 0 }
struct Probe: NSViewRepresentable {
    let counts: Counts
    func makeNSView(context: Context) -> NSView { counts.creates += 1; return NSView() }
    func updateNSView(_ view: NSView, context: Context) {}
}
struct Measured: Layout {
    let counts: Counts
    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        counts.measures += 1; return CGSize(width: 100, height: 100)
    }
    func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        subviews.first?.place(at: bounds.origin, proposal: ProposedViewSize(width: 100, height: 100))
    }
}
struct Root: View {
    @ObservedObject var inputs: Inputs
    let visibility: HUDVisibility
    let counts: Counts
    let axis: Axis
    var body: some View {
        let value = inputs.value
        SubtitlePanePresentation(visibility: visibility, axis: axis) {
            let _ = { counts.builds += 1; counts.lastValue = value }()
            Measured(counts: counts) { Probe(counts: counts) }
        }.frame(width: 600, height: 400)
    }
}
@main struct Checks {
    static func main() {
        let app = NSApplication.shared
        app.setActivationPolicy(.prohibited)
        Task { @MainActor in
            var checks: [String: Bool] = [:]
            for axis in [Axis.horizontal, .vertical] {
                let label = axis == .horizontal ? "horizontal" : "vertical"
                let counts = Counts(), inputs = Inputs()
                var time = 0.0
                let visibility = HUDVisibility(automatic: false, now: { time }, reduceMotion: { false })
                let host = NSHostingView(rootView: Root(inputs: inputs, visibility: visibility, counts: counts, axis: axis))
                let window = NSWindow(contentRect: NSRect(x: 0,y: 0,width: 600,height: 400),styleMask: [.borderless],backing: .buffered,defer: false)
                window.contentView = host
                @MainActor func settle() async {
                    try? await Task.sleep(nanoseconds: 100_000_000)
                    host.layoutSubtreeIfNeeded()
                    try? await Task.sleep(nanoseconds: 100_000_000)
                }
                await settle()
                checks[label+"DeferredUntilOpened"] = counts.builds == 0 && counts.measures == 0 && counts.creates == 0
                visibility.setVisible(true, animated: false); await settle()
                checks[label+"OpenBuildsAndMeasures"] = counts.builds > 0 && counts.measures > 0 && counts.creates == 1
                visibility.setVisible(false)
                time = 0.1; visibility.advance(); await settle()
                checks[label+"ClosingRetainsContent"] = visibility.progress > 0 && counts.creates == 1
                time = 0.3; visibility.advance(); await settle()
                let builds = counts.builds, measures = counts.measures
                inputs.value = 42; await settle()
                checks[label+"ClosedSkipsBuildAndMeasure"] = counts.builds == builds && counts.measures == measures
                visibility.setVisible(true, animated: false); await settle()
                checks[label+"ReopenKeepsStateAndFreshContent"] = counts.creates == 1 && counts.lastValue == 42
                checks[label+"NeverVisible"] = !window.isVisible
                window.orderOut(nil)
            }
            print(checks.sorted { $0.key < $1.key }.map { "\($0.key): \($0.value)" }.joined(separator: "\n"))
            exit(checks.values.allSatisfy { $0 } ? 0 : 1)
        }
        app.run()
    }
}
