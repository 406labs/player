import SwiftUI
import PlayerPresentation

struct ControllerSettingsView: View {
    @ObservedObject var preferences = PlayerPreferences.shared
    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack {
                Text("Controller layout").font(.title2.weight(.semibold))
                Spacer()
                Button("Reset layout") { preferences.resetController() }
            }.padding(.horizontal, 20)
            ControllerPreview(palette: preferences.currentPalette, options: preferences.controllerOptions,
                              height: preferences.displayedControllerHeight, previousNext: preferences.previousNext)
                .padding(.horizontal, 20)
            ScrollView {
                VStack(alignment: .leading, spacing: 16) {
                    SettingsSection(title: "Layout and sizing") {
                        HStack {
                            Text("Layout").frame(width: 130, alignment: .leading)
                            Picker("Layout", selection: $preferences.controllerOptions.arrangement) {
                                ForEach(ControllerArrangement.allCases, id: \.self) { Text($0.title).tag($0) }
                            }.labelsHidden().pickerStyle(.segmented)
                        }
                        HStack {
                            Text("Control size").frame(width: 130, alignment: .leading)
                            Picker("Control size", selection: $preferences.controllerOptions.size) {
                                ForEach(ControllerSize.allCases, id: \.self) { Text($0.title).tag($0) }
                            }.labelsHidden().pickerStyle(.segmented)
                        }
                        slider("Controller height", value: Binding(get: { preferences.displayedControllerHeight }, set: { preferences.controllerHeight = $0 }),
                               range: preferences.minimumControllerHeight...140, step: 4, suffix: "pt")
                        slider("Button spacing", value: $preferences.controllerOptions.spacing, range: 0...8, step: 1, suffix: "pt")
                        slider("Progress height", value: $preferences.controllerOptions.progressHeight, range: 2...16, step: 1, suffix: "pt")
                        Text("Progress height changes the thickness of the timeline. Narrow windows move the timeline above the buttons and group extra controls under More.")
                            .foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                        Picker("Time display", selection: $preferences.controllerOptions.timeDisplay) {
                            ForEach(ControllerTimeDisplay.allCases, id: \.self) { Text($0.title).tag($0) }
                        }
                    }
                    SettingsSection(title: "Visible buttons") {
                        LazyVGrid(columns: [GridItem(.flexible(), alignment: .leading), GridItem(.flexible(), alignment: .leading)], alignment: .leading, spacing: 12) {
                            Toggle("Episodes pane", isOn: $preferences.controllerOptions.showEpisodesButton)
                            Toggle("Previous / next file", isOn: $preferences.previousNext)
                            ForEach(ControllerButton.allCases, id: \.self) { button in
                                Toggle(button.title, isOn: Binding(get: { preferences.controllerOptions.visibleButtons.contains(button) }, set: { visible in
                                    if visible { preferences.controllerOptions.visibleButtons.insert(button) }
                                    else { preferences.controllerOptions.visibleButtons.remove(button) }
                                }))
                            }
                        }
                        Text("Play/pause and the progress bar stay visible.").foregroundStyle(.secondary)
                    }
                    Text("Changes apply immediately, including in full screen.").foregroundStyle(.secondary)
                }.padding(.horizontal, 20).padding(.bottom, 20)
            }
        }.padding(.top, 20)
    }
    private func slider(_ title: String, value: Binding<Double>, range: ClosedRange<Double>, step: Double, suffix: String) -> some View {
        HStack(spacing: 12) {
            Text(title).frame(width: 130, alignment: .leading)
            PlayerSlider(value: value, range: range, step: step, accent: preferences.accentColor, label: title).frame(height: 20)
            Text("\(Int(value.wrappedValue)) \(suffix)").monospacedDigit().frame(width: 54, alignment: .trailing)
        }
    }
}

struct ControllerPreview: View {
    let palette: ThemePalette
    let options: ControllerLayoutOptions
    let height: Double
    let previousNext: Bool
    var body: some View {
        VStack(spacing: 0) {
            HStack {
                Text("Live preview").font(.system(size: 12))
                Spacer()
                Text("Controls shown at actual size").font(.system(size: 12))
            }.foregroundStyle(palette.secondary).padding(.horizontal, 12).frame(maxHeight: .infinity)
            ControllerRail(options: options, height: height, previousNext: previousNext) {
                HStack(spacing: options.spacing) {
                    if options.showEpisodesButton { symbol("sidebar.left") }
                    if previousNext { symbol("backward.end.fill") }
                    if options.visibleButtons.contains(.seek) { symbol("gobackward.10") }
                    Image(systemName: "play.fill").font(.system(size: options.size.icon + 2, weight: .semibold))
                        .frame(width: options.size.play, height: options.size.play)
                        .background(palette.control, in: RoundedRectangle(cornerRadius: 8))
                    if options.visibleButtons.contains(.seek) { symbol("goforward.10") }
                    if previousNext { symbol("forward.end.fill") }
                }
            } tools: {
                HStack(spacing: options.spacing) { ForEach(options.tools, id: \.self) { symbol($0.symbol) } }
            } overflow: {
                symbol("ellipsis.circle")
            } timeline: {
                ViewThatFits(in: .horizontal) {
                    timeline(detail: 2)
                    timeline(detail: 1)
                    timeline(detail: 0)
                }
            }
            .background(palette.surface).overlay(alignment: .top) { palette.border.frame(height: 1) }
        }
        .foregroundStyle(palette.foreground).frame(height: 164)
        .background(palette.control).background(palette.surface)
        .clipShape(RoundedRectangle(cornerRadius: 8))
        .overlay { RoundedRectangle(cornerRadius: 8).strokeBorder(palette.border) }
        .accessibilityElement(children: .ignore).accessibilityLabel("Live controller layout preview")
    }
    private func symbol(_ name: String) -> some View {
        Image(systemName: name).font(.system(size: options.size.icon)).frame(width: options.size.button, height: options.size.button)
    }
    private func timeline(detail: Int) -> some View {
        HStack(spacing: 8) {
            if detail > 0 && options.timeDisplay != .hidden { Text("1:24").fixedSize() }
            PlaybackSlider(value: 84, duration: 236, media: nil, previewsEnabled: false,
                           accent: palette.accentColor, progressHeight: options.progressHeight,
                           onChange: { _ in }, onEditingChanged: { _ in })
                .allowsHitTesting(false).accessibilityHidden(true)
                .frame(minWidth: 48, idealWidth: 140, maxWidth: .infinity).frame(height: 32)
            if detail > 1 && (options.timeDisplay == .duration || options.timeDisplay == .remaining) {
                Text(options.timeDisplay == .remaining ? "−2:32" : "3:56").fixedSize()
            }
        }.font(.system(size: 11, design: .monospaced)).foregroundStyle(palette.secondary)
    }
}
