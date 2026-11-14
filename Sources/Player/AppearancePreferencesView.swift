import SwiftUI

struct SettingsSection<Content: View>: View {
    let title: String
    @ViewBuilder var content: () -> Content
    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text(title).font(.headline)
            content()
        }
        .modifier(SettingsCardStyle())
    }
}

struct SettingsCardStyle: ViewModifier {
    func body(content: Content) -> some View {
        content.padding(16).frame(maxWidth: .infinity, alignment: .leading)
            .background(.primary.opacity(0.025), in: RoundedRectangle(cornerRadius: 12))
            .overlay { RoundedRectangle(cornerRadius: 12).strokeBorder(.primary.opacity(0.1)) }
    }
}

struct SettingsGroupBoxStyle: GroupBoxStyle {
    func makeBody(configuration: Configuration) -> some View {
        VStack(alignment: .leading, spacing: 12) {
            configuration.label.font(.headline)
            configuration.content
        }.modifier(SettingsCardStyle())
    }
}

struct AppearancePreferencesView: View {
    @ObservedObject var preferences = PlayerPreferences.shared
    private var draftState = State<PlayerTheme?>(initialValue: nil)
    private var confirmingDelete = State(initialValue: false)
    private var draft: PlayerTheme? {
        get { draftState.wrappedValue }
        nonmutating set { draftState.wrappedValue = newValue }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack {
                VStack(alignment: .leading, spacing: 4) {
                    Text("Appearance").font(.title2.weight(.semibold))
                    Text("One theme, two palettes.").foregroundStyle(.secondary)
                }
                Spacer()
                Picker("Appearance", selection: $preferences.appearance) {
                    Text("System").tag("System")
                    Text("Light").tag("Light")
                    Text("Dark").tag("Dark")
                }.pickerStyle(.segmented).labelsHidden().frame(width: 240)
                    .accessibilityIdentifier("theme-appearance")
            }
            SettingsSection(title: "Theme") {
                LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 10), count: 3), spacing: 10) {
                    ForEach(preferences.allThemes) { theme in
                        ThemeCard(theme: theme, mode: preferences.resolvedMode, selected: preferences.skin == theme.id) {
                            preferences.skin = theme.id
                        }
                    }
                }
                HStack {
                    Button(preferences.selectedTheme.isBuiltIn ? "Customize…" : "Edit theme…") {
                        draft = preferences.draftTheme()
                    }
                    if !preferences.selectedTheme.isBuiltIn {
                        Button("Duplicate…") { draft = preferences.draftTheme(copy: true) }
                        Spacer()
                        Button("Delete…") { confirmingDelete.wrappedValue = true }
                    }
                }
                Text("Selecting a theme applies it immediately. Customize both palettes before saving.")
                    .foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
            SettingsSection(title: "Controller layout") {
                ControllerPreview(palette: preferences.currentPalette, height: preferences.controllerHeight,
                                  previousNext: preferences.previousNext)
                HStack(spacing: 12) {
                    Text("Controller height")
                    Slider(value: $preferences.controllerHeight, in: 48...140, step: 4)
                        .accessibilityLabel("Controller height").accessibilityIdentifier("controller-height")
                    Text("\(Int(preferences.controllerHeight)) pt").monospacedDigit().frame(width: 48, alignment: .trailing)
                }
                HStack {
                    Toggle("Show previous and next file buttons", isOn: $preferences.previousNext)
                    Spacer()
                    Button("Reset layout") { preferences.resetController() }
                }
            }
            HStack {
                Text("Layout changes apply immediately.").foregroundStyle(.secondary)
                Spacer()
                Button("Reset appearance") { preferences.resetTheme() }
                    .help("Use Mineral in Dark mode. Your saved themes and controller layout are kept.")
            }
        }
        .padding(20)
        .sheet(item: draftState.projectedValue) { theme in
            ThemeEditor(theme: theme, mode: preferences.resolvedMode, preferences: preferences)
        }
        .alert("Delete “\(preferences.selectedTheme.name)”?", isPresented: confirmingDelete.projectedValue) {
            Button("Cancel", role: .cancel) { }
            Button("Delete", role: .destructive) { preferences.deleteTheme(id: preferences.skin) }
        } message: { Text("Player will switch to Mineral. This saved theme will be removed.") }
    }
}

struct ThemeCard: View {
    let theme: PlayerTheme
    let mode: String
    let selected: Bool
    let select: () -> Void
    private var palette: ThemePalette { theme.palette(for: mode) }

    var body: some View {
        Button(action: select) {
            VStack(alignment: .leading, spacing: 0) {
                HStack(spacing: 8) {
                    Image(systemName: "play.fill").foregroundStyle(palette.accentForeground)
                        .frame(width: 26, height: 26).background(palette.accentColor, in: RoundedRectangle(cornerRadius: 6))
                    VStack(alignment: .leading, spacing: 5) {
                        RoundedRectangle(cornerRadius: 2).fill(palette.foreground.opacity(0.65)).frame(width: 56, height: 4)
                        RoundedRectangle(cornerRadius: 2).fill(palette.foreground.opacity(0.2)).frame(width: 36, height: 4)
                    }
                    Spacer(minLength: 0)
                    HStack(spacing: 3) {
                        Circle().fill(theme.light.surface).overlay { Circle().strokeBorder(palette.foreground.opacity(0.25)) }
                        Circle().fill(theme.dark.surface).overlay { Circle().strokeBorder(palette.foreground.opacity(0.25)) }
                    }.frame(width: 22, height: 10)
                }.padding(10).background(palette.surface)
                HStack {
                    Text(theme.name).fontWeight(.medium).lineLimit(1)
                    Spacer(minLength: 2)
                    Image(systemName: selected ? "checkmark.circle.fill" : "circle")
                        .opacity(selected ? 1 : 0.2)
                }.padding(.horizontal, 10).padding(.vertical, 8)
                    .foregroundStyle(palette.foreground).background(palette.surface)
            }
            .clipShape(RoundedRectangle(cornerRadius: 8))
            .overlay { RoundedRectangle(cornerRadius: 8).strokeBorder(selected ? Color.primary : Color.primary.opacity(0.15), lineWidth: selected ? 2 : 1) }
        }.buttonStyle(.plain)
            .help(theme.name).accessibilityLabel(theme.name)
            .accessibilityValue(selected ? "Selected" : "")
            .accessibilityIdentifier("theme-\(theme.id)")
    }
}

/// Uses the rail's actual point height and control sizes, with a shortened timeline.
struct ControllerPreview: View {
    let palette: ThemePalette
    let height: Double
    let previousNext: Bool
    var body: some View {
        VStack(spacing: 0) {
            HStack {
                Text("Controller preview").font(.system(size: 12))
                Spacer()
                Text("Actual height").font(.system(size: 12))
            }.foregroundStyle(palette.secondary).padding(.horizontal, 12)
                .frame(maxHeight: .infinity)
            HStack(spacing: 10) {
                HStack(spacing: 0) {
                    if previousNext { symbol("backward.end.fill") }
                    symbol("gobackward.10")
                    Image(systemName: "play.fill").font(.system(size: 16, weight: .semibold))
                        .frame(width: 38, height: 38).background(palette.control, in: RoundedRectangle(cornerRadius: 8))
                    symbol("goforward.10")
                    if previousNext { symbol("forward.end.fill") }
                }
                Text("1:24").font(.system(size: 11, design: .monospaced)).foregroundStyle(palette.secondary)
                GeometryReader { geometry in
                    Capsule().fill(palette.foreground.opacity(0.15)).frame(height: 4)
                        .overlay(alignment: .leading) { Capsule().fill(palette.accentColor).frame(width: geometry.size.width * 0.36, height: 4) }
                        .frame(maxHeight: .infinity)
                }.frame(height: 32)
                symbol("speaker.wave.2")
                symbol("captions.bubble")
                symbol("arrow.up.left.and.arrow.down.right")
            }
            .padding(.horizontal, 10).frame(height: height)
            .background(palette.surface)
            .overlay(alignment: .top) { palette.border.frame(height: 1) }
        }
        .foregroundStyle(palette.foreground)
        .frame(height: 164).background(palette.control)
        .background(palette.surface)
        .clipShape(RoundedRectangle(cornerRadius: 8))
        .overlay { RoundedRectangle(cornerRadius: 8).strokeBorder(palette.border) }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Controller preview, \(Int(height)) points tall, previous and next buttons \(previousNext ? "shown" : "hidden")")
    }
    private func symbol(_ name: String) -> some View {
        Image(systemName: name).font(.system(size: 14)).frame(width: 32, height: 32)
    }
}

struct ThemeEditor: View {
    @Environment(\.dismiss) private var dismiss
    @ObservedObject var preferences: PlayerPreferences
    private var draftState: State<PlayerTheme>
    private var modeState: State<String>
    private var draft: PlayerTheme {
        get { draftState.wrappedValue }
        nonmutating set { draftState.wrappedValue = newValue }
    }
    private var mode: String {
        get { modeState.wrappedValue }
        nonmutating set { modeState.wrappedValue = newValue }
    }
    private let original: PlayerTheme
    init(theme: PlayerTheme, mode: String, preferences: PlayerPreferences) {
        self.preferences = preferences
        self.original = theme
        draftState = State(initialValue: theme)
        modeState = State(initialValue: mode)
    }
    private var palette: ThemePalette { draft.palette(for: mode) }
    private var nameError: String? { preferences.themeNameError(draft.name, excluding: draft.id) }

    var body: some View {
        VStack(alignment: .leading, spacing: 20) {
            VStack(alignment: .leading, spacing: 6) {
                Text("Customize theme").font(.title2.weight(.semibold))
                Text("Edit each palette. Your app changes when you save.").foregroundStyle(.secondary)
            }
            HStack {
                Text("Name").frame(width: 50, alignment: .leading)
                TextField("Theme name", text: draftState.projectedValue.name).textFieldStyle(.roundedBorder)
                    .accessibilityIdentifier("theme-name")
            }
            if let nameError { Text(nameError).foregroundStyle(.secondary) }
            HStack(alignment: .top, spacing: 24) {
                VStack(alignment: .leading, spacing: 18) {
                    Text("Palette").font(.headline)
                    Picker("Edit palette", selection: modeState.projectedValue) {
                        Text("Light").tag("Light"); Text("Dark").tag("Dark")
                    }.labelsHidden().pickerStyle(.segmented)
                    colorRow("Accent", accent: true)
                    colorRow("Background", accent: false)
                    Button("Reset this palette") { draft.setPalette(original.palette(for: mode), for: mode) }
                    Text("Text and controls adapt to the background for readable contrast.")
                        .foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                }.frame(width: 240)
                ThemeSample(palette: palette).frame(maxWidth: .infinity)
            }
            Divider()
            HStack {
                HStack(spacing: 6) {
                    Circle().fill(draft.light.accentColor).frame(width: 10, height: 10)
                    Text("Light")
                    Circle().fill(draft.dark.accentColor).frame(width: 10, height: 10).padding(.leading, 8)
                    Text("Dark")
                }.foregroundStyle(.secondary)
                Spacer()
                Button("Cancel") { dismiss() }.keyboardShortcut(.cancelAction)
                Button("Save theme") { if preferences.saveTheme(draft) { dismiss() } }
                    .keyboardShortcut(.defaultAction).disabled(nameError != nil || !draft.isValid)
            }
        }
        .padding(24).frame(width: 700)
        .background(preferences.surface).preferredColorScheme(preferences.colorScheme)
    }
    private func colorRow(_ title: String, accent: Bool) -> some View {
        HStack {
            Text(title)
            Spacer()
            Text("#\(accent ? palette.accent : palette.background)").font(.system(.body, design: .monospaced)).foregroundStyle(.secondary)
            ColorPicker(title, selection: Binding(get: { accent ? palette.accentColor : palette.surface }, set: { color in
                guard let hex = ThemePalette.hex(color) else { return }
                var palette = self.palette
                if accent { palette.accent = hex } else { palette.background = hex }
                draft.setPalette(palette, for: mode)
            }), supportsOpacity: false).labelsHidden().id("\(mode)-\(title)")
        }
    }
}

struct ThemeSample: View {
    let palette: ThemePalette
    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack {
                Image(systemName: "play.rectangle.fill").foregroundStyle(palette.accentColor)
                Text("Player").fontWeight(.semibold)
                Spacer()
                Text("Preview").foregroundStyle(palette.secondary)
            }
            Rectangle().fill(palette.border).frame(height: 1)
            Text("Your next episode").font(.title3.weight(.semibold))
            Text("Text, fields, and controls follow this palette.")
                .foregroundStyle(palette.secondary).fixedSize(horizontal: false, vertical: true)
            HStack {
                Image(systemName: "magnifyingglass")
                Text("Search history")
                Spacer()
            }.foregroundStyle(palette.secondary).padding(10)
                .background(palette.control, in: RoundedRectangle(cornerRadius: 6))
                .overlay { RoundedRectangle(cornerRadius: 6).strokeBorder(palette.border) }
            HStack {
                Image(systemName: "play.fill")
                Text("Resume playback").fontWeight(.medium)
            }.padding(.horizontal, 12).padding(.vertical, 9)
                .foregroundStyle(palette.accentForeground)
                .background(palette.accentColor, in: RoundedRectangle(cornerRadius: 7))
            GeometryReader { geometry in
                Capsule().fill(palette.control)
                    .overlay(alignment: .leading) { Capsule().fill(palette.accentColor).frame(width: geometry.size.width * 0.6) }
            }.frame(height: 4)
            HStack { Text("24:18"); Spacer(); Text("16:42 left") }.foregroundStyle(palette.secondary)
        }.padding(18).foregroundStyle(palette.foreground).background(palette.surface)
            .clipShape(RoundedRectangle(cornerRadius: 10))
            .overlay { RoundedRectangle(cornerRadius: 10).strokeBorder(palette.border) }
            .accessibilityElement(children: .ignore).accessibilityLabel("Theme preview")
    }
}
