import SwiftUI

struct SettingsSegments<Value: Hashable>: View {
    let label: String
    @Binding var selection: Value
    let options: [(value: Value, title: String)]
    @ObservedObject private var preferences = PlayerPreferences.shared
    @Environment(\.layoutDirection) private var layoutDirection
    @Environment(SettingsTabFocus.self) private var tabFocus: SettingsTabFocus?
    @FocusState private var focused: Value?

    init(_ label: String, selection: Binding<Value>, options: [(Value, String)]) {
        self.label = label
        self._selection = selection
        self.options = options
    }

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: 7, style: .continuous)
        HStack(spacing: 0) {
            ForEach(options, id: \.value) { option in
                if option.value != options.first?.value {
                    Rectangle().fill(.primary.opacity(0.2)).frame(width: 1)
                        .accessibilityHidden(true)
                }
                let selected = selection == option.value
                Button {
                    selection = option.value
                } label: {
                    Text(option.title).lineLimit(1)
                        .padding(.horizontal, 14).frame(minWidth: 64, maxWidth: .infinity, maxHeight: .infinity)
                        .foregroundStyle(selected ? preferences.accentForeground : Color.primary)
                        .background(selected ? preferences.accentColor : Color.clear)
                        .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .focused($focused, equals: option.value)
                .focusEffectDisabled(tabFocus?.showsKeyboardFocus == false)
            }
        }
        .fixedSize(horizontal: true, vertical: false)
        .frame(height: 28)
        .background(.primary.opacity(0.07))
        .clipShape(shape)
        .overlay { shape.strokeBorder(.primary.opacity(0.16)).allowsHitTesting(false) }
        .onKeyPress(keys: [.leftArrow, .rightArrow]) { press in
            guard let index = options.firstIndex(where: { $0.value == focused }) else { return .ignored }
            let forward = (press.key == .rightArrow) == (layoutDirection == .leftToRight)
            let next = index + (forward ? 1 : -1)
            if options.indices.contains(next) {
                selection = options[next].value
                focused = selection
            }
            return .handled
        }
        .accessibilityRepresentation {
            Picker(label, selection: $selection) {
                ForEach(options, id: \.value) { Text($0.title).tag($0.value) }
            }.pickerStyle(.segmented)
        }
    }
}
