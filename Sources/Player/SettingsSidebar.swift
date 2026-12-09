import SwiftUI

enum SettingsPage: String, CaseIterable {
    case appearance = "Appearance"
    case controller = "Controller"
    case playback = "Playback"
    case subtitles = "Subtitles"
    case finder = "Finder"
    case openSubtitles = "OpenSubtitles"
    case tvmaze = "TVmaze"

    var symbol: String {
        switch self {
        case .appearance: "paintpalette"
        case .controller: "slider.horizontal.3"
        case .playback: "play.circle"
        case .subtitles: "captions.bubble"
        case .finder: "folder"
        case .openSubtitles: "text.bubble"
        case .tvmaze: "tv"
        }
    }
}

struct SettingsSidebar: View {
    @Binding var selection: SettingsPage
    let palette: ThemePalette
    @Environment(SettingsTabFocus.self) private var focus: SettingsTabFocus?
    @FocusState private var focusedPage: SettingsPage?

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 2) {
                rows([.appearance, .controller, .playback, .subtitles])
                Text("Integrations")
                    .font(.caption.weight(.semibold))
                    .foregroundStyle(.secondary)
                    .padding(.leading, 8)
                    .padding(.top, 16)
                    .padding(.bottom, 4)
                    .accessibilityAddTraits(.isHeader)
                rows([.finder, .openSubtitles, .tvmaze])
            }
            .padding(.horizontal, 10)
            .padding(.vertical, 14)
        }
        .frame(width: 168)
        .background(.primary.opacity(0.025))
        .onKeyPress(keys: [.upArrow, .downArrow]) { press in
            let pages = SettingsPage.allCases
            guard let focusedPage, let index = pages.firstIndex(of: focusedPage) else { return .ignored }
            let next = index + (press.key == .downArrow ? 1 : -1)
            if pages.indices.contains(next) {
                selection = pages[next]
                self.focusedPage = selection
            }
            return .handled
        }
        .accessibilityElement(children: .contain)
        .accessibilityLabel("Settings pages")
    }

    private func rows(_ pages: [SettingsPage]) -> some View {
        ForEach(pages, id: \.self) { page in
            let selected = selection == page
            Button {
                selection = page
            } label: {
                HStack(spacing: 8) {
                    Image(systemName: page.symbol)
                        .font(.system(size: 13))
                        .frame(width: 16)
                        .foregroundStyle(selected ? palette.accentForeground : Color.secondary)
                        .accessibilityHidden(true)
                    Text(page.rawValue)
                        .fontWeight(selected ? .semibold : .regular)
                }
                .foregroundStyle(selected ? palette.accentForeground : Color.primary)
                .padding(.horizontal, 8)
                .frame(maxWidth: .infinity, alignment: .leading)
                .frame(height: 32)
                .background(selected ? palette.accentColor : Color.clear, in: RoundedRectangle(cornerRadius: 6))
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .focused($focusedPage, equals: page)
            .focusEffectDisabled(focus?.showsKeyboardFocus == false)
            .accessibilityAddTraits(selected ? .isSelected : [])
        }
    }
}
