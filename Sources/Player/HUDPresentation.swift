import PlayerPresentation
import SwiftUI

struct HUDPresentation<Content: View>: View {
    let visibility: HUDVisibility
    @ViewBuilder var content: () -> Content

    var body: some View {
        content()
            .opacity(visibility.progress)
            .offset(y: (1 - visibility.progress) * 8)
            .allowsHitTesting(visibility.isVisible)
            .accessibilityHidden(!visibility.isVisible)
    }
}
