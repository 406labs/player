import SwiftUI
import PlayerPresentation

/// Shared chrome for actions in both subtitle sync panes, including menu labels.
struct SubtitleButtonStyle: ButtonStyle {
    var prominent = false
    var selected = false
    var iconOnly = false

    func makeBody(configuration: Configuration) -> some View {
        configuration.label.modifier(SubtitleButtonSurface(prominent: prominent, selected: selected,
                                                           iconOnly: iconOnly, pressed: configuration.isPressed))
    }
}

struct SubtitleButtonSurface: ViewModifier {
    var prominent = false
    var selected = false
    var iconOnly = false
    var pressed = false
    @ObservedObject var preferences = PlayerPreferences.shared
    @Environment(\.isEnabled) private var enabled
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    private let hovered = State(initialValue: false)

    func body(content: Content) -> some View {
        let accent = preferences.accentColor
        let highlighted = enabled && (hovered.wrappedValue || pressed)
        content
            .font(.system(size: 11, weight: .medium))
            .foregroundStyle(prominent ? preferences.accentForeground : selected ? accent : Color.primary)
            .padding(.horizontal, iconOnly ? 0 : 10)
            .frame(minWidth: 28, minHeight: prominent ? 36 : 28, maxHeight: prominent ? 36 : 28)
            .background {
                RoundedRectangle(cornerRadius: 7)
                    .fill(prominent ? accent : selected ? accent.opacity(highlighted ? 0.18 : 0.1)
                          : Color.primary.opacity(highlighted ? 0.09 : 0.025))
            }
            .overlay {
                RoundedRectangle(cornerRadius: 7)
                    .strokeBorder(prominent ? .clear : selected ? accent.opacity(0.55)
                                  : Color.primary.opacity(highlighted ? 0.3 : 0.2))
                    .allowsHitTesting(false)
            }
            .brightness(enabled && pressed ? -0.06 : prominent && highlighted ? 0.05 : 0)
            .opacity(enabled ? 1 : 0.4)
            .contentShape(RoundedRectangle(cornerRadius: 7))
            .onHover { hovered.wrappedValue = $0 }
            .animation(reduceMotion ? nil : .easeOut(duration: 0.12), value: highlighted)
    }
}
