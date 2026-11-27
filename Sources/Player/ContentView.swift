import SwiftUI
import PlayerCore
import UniformTypeIdentifiers

var accent: Color { PlayerPreferences.shared.accentColor }
private var surface: Color { PlayerPreferences.shared.surface }
private var canvas: Color { PlayerPreferences.shared.canvas }
private var hairline: Color { Color.primary.opacity(0.09) }

private struct SubtitleCompanionLayout<Content: View>: View {
    @ObservedObject var drawer: HUDVisibility
    @ObservedObject var sidebar: HUDVisibility
    @ObservedObject var clip: HUDVisibility
    @ViewBuilder var content: (Bool) -> Content
    var body: some View {
        GeometryReader { geometry in
            ScrollView { content(drawer.isAnimating || sidebar.isAnimating || clip.isAnimating).frame(height: max(480, geometry.size.height)) }
        }
        .frame(width: 320)
    }
}

struct PlayerButtonStyle: ButtonStyle {
    var prominent = false
    var selected = false
    var outlined = false

    func makeBody(configuration: Configuration) -> some View {
        ButtonSurface(configuration: configuration, prominent: prominent, selected: selected, outlined: outlined)
    }

    private struct ButtonSurface: View {
        let configuration: ButtonStyle.Configuration
        let prominent: Bool
        let selected: Bool
        let outlined: Bool
        @ObservedObject private var preferences = PlayerPreferences.shared
        @Environment(\.isEnabled) private var enabled
        // Store State directly so Command Line Tools builds do not need SwiftUIMacros.
        private var hoverState = State<Bool>(initialValue: false)

        var body: some View {
            configuration.label
                .foregroundStyle(prominent ? preferences.accentForeground : selected ? accent : Color.primary)
                .background {
                    RoundedRectangle(cornerRadius: 8)
                        .fill(prominent ? accent : selected ? accent.opacity(0.12) : Color.primary.opacity(hoverState.wrappedValue ? 0.09 : 0))
                }
                .brightness(configuration.isPressed ? -0.08 : 0)
                .overlay(RoundedRectangle(cornerRadius: 8).stroke(outlined ? Color.primary.opacity(0.22) : .clear).allowsHitTesting(false))
                .opacity(enabled ? 1 : 0.35)
                .contentShape(RoundedRectangle(cornerRadius: 8))
                .onHover { hoverState.wrappedValue = $0 }
                .animation(.easeOut(duration: 0.12), value: hoverState.wrappedValue)
        }
    }
}

struct ContentView: View {
    @ObservedObject var model: PlayerModel
    @ObservedObject private var preferences = PlayerPreferences.shared
    private var volumePopover = State<Bool>(initialValue: false)
    private var subtitleSearchFocused = FocusState<Bool>()

    var body: some View {
        VStack(spacing: 0) {
            if model.media == nil {
                homeHeader
                hairline.frame(height: 1)
            }
            HStack(spacing: 0) {
                if model.media != nil {
                    EpisodeSidebar(model: model, visibility: model.episodePanelVisibility)
                }
                VStack(spacing: 0) {
                    ZStack {
                        Color.black
                        VideoSurface(model: model, sidebar: model.subtitlePanelVisibility,
                                     drawer: model.visualSubtitlePanelVisibility, clip: model.clipPanelVisibility,
                                     episodes: model.episodePanelVisibility)
                        if model.isPictureInPicture {
                            VStack(spacing: 12) {
                                Image(systemName: "pip").font(.system(size: 30))
                                Text("Playing in picture-in-picture").font(.headline)
                                Button("Return to player") { model.onTogglePictureInPicture?() }
                                    .buttonStyle(.bordered)
                            }.foregroundStyle(.white.opacity(0.75))
                        }
                        if model.media == nil { welcome }
                    }
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .background {
                        GeometryReader { geometry in
                            Color.clear.onChange(of: geometry.size.height, initial: true) { _, height in
                                model.fullscreenVideoHeight = height
                            }
                        }
                    }
                    .overlay(alignment: .topLeading) {
                        if let indicator = model.indicator {
                            indicatorView(indicator).padding(28).allowsHitTesting(false)
                        }
                    }
                    .overlay(alignment: .bottomTrailing) {
                        PlaybackProgressReader(progress: model.playbackProgress, enabled: model.playbackIntro != nil || model.playbackOutro != nil) {
                            if let segment = model.skippableSegment, !model.isPictureInPicture {
                                EpisodeSkipButton(model: model, kind: segment)
                                    .padding(.trailing, 24)
                                    .padding(.bottom, model.isFullscreen ? max(24, model.fullscreenHUDHeight + 16) : 24)
                            }
                        }
                    }
                    .overlay(alignment: .bottom) {
                        if model.isFullscreen && model.media != nil {
                            HUDPresentation(visibility: model.fullscreenHUD) {
                                controls
                                    .background {
                                        GeometryReader { geometry in
                                            Color.clear.onChange(of: geometry.size.height, initial: true) { _, height in
                                                model.fullscreenHUDHeight = height
                                            }
                                        }
                                    }
                                    .onHover { model.fullscreenControlsHovered = $0 && model.fullscreenControlsVisible }
                                    .onChange(of: model.fullscreenControlsVisible) { _, visible in
                                        if !visible { model.fullscreenControlsHovered = false }
                                    }
                                    .onDisappear { model.fullscreenControlsHovered = false }
                            }
                        }
                    }
                    if !model.isFullscreen && model.media != nil { controls }
                }
                if model.media != nil {
                    SubtitlePanePresentation(visibility: model.subtitlePanelVisibility, axis: .horizontal) {
                        HStack(spacing: 0) {
                            hairline.frame(width: 1)
                            SubtitleCompanionLayout(drawer: model.visualSubtitlePanelVisibility,
                                                    sidebar: model.subtitlePanelVisibility, clip: model.clipPanelVisibility) { resizing in
                                subtitlePanel(isResizing: resizing)
                            }
                        }
                    }
                }
            }
            if model.media != nil {
                VisualSubtitleDrawer(model: model, visibility: model.visualSubtitlePanelVisibility)
            }
            if model.media != nil {
                SubtitlePanePresentation(visibility: model.clipPanelVisibility, axis: .vertical) {
                    VStack(spacing: 0) {
                        Divider()
                        ClipExportView(model: model, exporter: model.clipExporter)
                    }
                }
            }
            if let notice = model.notice, !model.isFullscreen || model.media == nil {
                HStack(alignment: .top) {
                    Image(systemName: "info.circle").foregroundStyle(accent)
                    Text(notice).font(.body).textSelection(.enabled)
                    Spacer()
                    Button { model.notice = nil } label: { Image(systemName: "xmark").frame(width: 24, height: 24) }
                        .buttonStyle(PlayerButtonStyle()).accessibilityLabel("Dismiss message")
                }
                .padding(12).background(Color.primary.opacity(0.06))
            }
            ClipExportStatusView(model: model, exporter: model.clipExporter)
        }
        .sheet(isPresented: $model.showJumpToTime) { JumpToTimeView(model: model) }
        .sheet(isPresented: $model.showBookmarkTime) { JumpToTimeView(model: model, bookmarking: true) }
        .sheet(isPresented: $model.showShortcuts) { ShortcutSheet(model: model) }
        .sheet(isPresented: $model.showOnlineSubtitles) {
            if let media = model.media { SubtitleSearchView(player: model, media: media) }
        }
        .sheet(item: $model.nextFilePrompt) { prompt in NextFilePromptView(model: model, prompt: prompt) }
        .onChange(of: model.nextFilePrompt?.id) { _, id in
            if id != nil && model.isPictureInPicture { model.onTogglePictureInPicture?() }
        }
        .background(surface)
        .ignoresSafeArea(.container, edges: model.isFullscreen && model.media != nil ? .all : [])
        .foregroundStyle(Color.primary)
        .tint(accent)
        .preferredColorScheme(preferences.colorScheme)
        .onChange(of: model.isFullscreen) { _, _ in
            volumePopover.wrappedValue = false
            model.fullscreenControlsHovered = false
            model.fullscreenControlsVisible = false
        }
        .onChange(of: volumePopover.wrappedValue) { _, open in model.fullscreenPopoverOpen = open }
        .onChange(of: model.showSubtitles) { _, visible in
            if !visible { subtitleSearchFocused.wrappedValue = false }
        }
        .overlay { if model.dropTargeted { RoundedRectangle(cornerRadius: 8).stroke(accent, lineWidth: 3).padding(5).allowsHitTesting(false) } }
        .onDrop(of: [.fileURL], isTargeted: $model.dropTargeted) { providers in
            guard let provider = providers.first else { return false }
            _ = provider.loadObject(ofClass: URL.self) { url, _ in
                if let url { DispatchQueue.main.async { model.open(url) } }
            }
            return true
        }
    }

    private func indicatorView(_ indicator: PlaybackIndicator) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            Label(indicator.text, systemImage: indicator.symbol)
                .font(.system(size: 18, weight: .semibold)).monospacedDigit()
                .lineLimit(2)
            if let chapterName = indicator.chapterName {
                Text(chapterName)
                    .font(.system(size: 13, weight: .medium)).foregroundStyle(.white.opacity(0.75))
                    .lineLimit(2).frame(maxWidth: 260, alignment: .leading).fixedSize(horizontal: false, vertical: true)
            }
            if let progress = indicator.progress {
                Capsule().fill(.white.opacity(0.12))
                    .frame(width: 180, height: 5)
                    .overlay(alignment: .leading) {
                        Capsule().fill(accent).frame(width: 180 * min(1, max(0, progress)), height: 5)
                    }
                    .accessibilityLabel("Progress")
                    .accessibilityValue(Text(min(1, max(0, progress)), format: .percent))
            }
        }
        .foregroundStyle(.white)
        .padding(.horizontal, 20).padding(.vertical, 16)
        .background(.black.opacity(0.75), in: RoundedRectangle(cornerRadius: 14))
        .overlay(RoundedRectangle(cornerRadius: 14).stroke(.white.opacity(0.12)))
        .transaction { $0.animation = nil; $0.disablesAnimations = true }
        .accessibilityElement(children: .combine)
    }

    private var homeHeader: some View {
        HStack(spacing: 10) {
            Image(systemName: "play.rectangle.fill").font(.system(size: 20)).foregroundStyle(accent)
            Text("Player").font(.system(size: 13, weight: .semibold))
            Spacer(minLength: 12)
            if !model.history.isEmpty {
                openFileButton
            }
        }
        .frame(height: 56).padding(.horizontal, 14)
    }

    private func iconButton(_ symbol: String, help: String, selected: Bool = false, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: symbol).font(.system(size: 15)).frame(width: 32, height: 32)
        }
        .buttonStyle(PlayerButtonStyle(selected: selected)).help(help).accessibilityLabel(help)
    }

    private var openFileButton: some View {
        Button { model.openPanel() } label: {
            HStack(spacing: 16) {
                Label("Open file", systemImage: "plus")
                Text("⌘O").opacity(0.55)
            }.font(.system(size: 12, weight: .medium)).padding(.horizontal, 13).padding(.vertical, 9)
        }.buttonStyle(PlayerButtonStyle(prominent: true)).help("Open media · ⌘O")
    }

    @ViewBuilder private var welcome: some View {
        if model.history.isEmpty { firstLaunch }
        else { HistoryView(model: model) }
    }

    private var firstLaunch: some View {
        VStack(spacing: 0) {
            ZStack {
                RoundedRectangle(cornerRadius: 20).fill(accent.opacity(0.08)).frame(width: 76, height: 76)
                Image(systemName: "play.fill").font(.system(size: 27)).foregroundStyle(accent).offset(x: 2)
            }
            Text("Ready when you are").font(.system(size: 25, weight: .semibold)).padding(.top, 24)
            Text("Drop a video or audio file here.")
                .font(.system(size: 13)).foregroundStyle(.secondary).padding(.top, 8)
            openFileButton.padding(.top, 22)
            Text("Recently played files will appear here.")
                .font(.body).foregroundStyle(.secondary).padding(.top, 32)
        }.frame(maxWidth: .infinity, maxHeight: .infinity).background(canvas)
    }

    private var layout: ControllerLayoutOptions { preferences.controllerOptions }

    private var controls: some View {
        ControllerRail(options: layout, height: preferences.displayedControllerHeight, previousNext: preferences.previousNext) {
            transportControls
        } tools: {
            utilityControls
        } overflow: {
            overflowControls
        } timeline: {
            ViewThatFits(in: .horizontal) {
                playbackTimeline(detail: 2)
                playbackTimeline(detail: 1)
                playbackTimeline(detail: 0)
            }
        }
        .background(surface)
        .overlay(alignment: .top) { hairline.frame(height: 1) }
        .disabled(model.media == nil)
    }

    private var transportControls: some View {
        HStack(spacing: layout.spacing) {
            if layout.showEpisodesButton {
                railButton("sidebar.left", help: "Episodes · ⌘ E", selected: model.showEpisodes) { model.showEpisodes.toggle() }
            }
            if preferences.previousNext {
                railButton("backward.end.fill", help: "Previous file · P") { model.navigateFolder(-1) }
                    .disabled(model.adjacentFile(-1) == nil)
            }
            if layout.visibleButtons.contains(.seek) {
                railButton("gobackward.10", help: "Back 10 seconds · ←") { model.skip(-10) }
            }
            Button { model.togglePause() } label: {
                Image(systemName: model.paused ? "play.fill" : "pause.fill")
                    .font(.system(size: layout.size.icon + 2, weight: .semibold)).offset(x: model.paused ? 1 : 0)
                    .frame(width: layout.size.play, height: layout.size.play)
                    .background(.primary.opacity(0.08), in: RoundedRectangle(cornerRadius: 8))
            }.buttonStyle(PlayerButtonStyle()).help("Play / pause · Space")
                .accessibilityLabel(model.paused ? "Play" : "Pause")
            if layout.visibleButtons.contains(.seek) {
                railButton("goforward.10", help: "Forward 10 seconds · →") { model.skip(10) }
            }
            if preferences.previousNext {
                railButton("forward.end.fill", help: "Next file · N") { model.navigateFolder(1) }
                    .disabled(model.adjacentFile(1) == nil)
            }
        }
    }

    private var utilityControls: some View {
        HStack(spacing: layout.spacing) {
            if layout.visibleButtons.contains(.volume) {
                railButton(model.volume == 0 ? "speaker.slash" : "speaker.wave.2", help: "Volume", selected: volumePopover.wrappedValue) {
                    volumePopover.wrappedValue.toggle()
                }.popover(isPresented: volumePopover.projectedValue, arrowEdge: .bottom) { volumeControls }
            }
            if layout.visibleButtons.contains(.audio) {
                Menu { audioMenuContent } label: { railSymbol("waveform") }
                    .menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize().disabled(model.audioTracks.isEmpty)
                    .help("Audio track and timing · A").accessibilityLabel("Audio track and timing")
            }
            if layout.visibleButtons.contains(.subtitles) {
                Menu { subtitleMenuContent } label: { railSymbol("captions.bubble") }
                    .menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize()
                    .help("Subtitle track · S").accessibilityLabel("Subtitle track")
            }
            if layout.visibleButtons.contains(.pictureInPicture) {
                railButton("pip", help: "Picture in Picture · ⌥⌘P", selected: model.isPictureInPicture) { model.onTogglePictureInPicture?() }
                    .disabled(!model.canPictureInPicture)
            }
            if layout.visibleButtons.contains(.fullscreen) {
                railButton("arrow.up.left.and.arrow.down.right", help: "Full screen · ⌘F") { NSApp.keyWindow?.toggleFullScreen(nil) }
            }
        }
    }

    private var overflowControls: some View {
        Menu {
            if layout.visibleButtons.contains(.volume) {
                Button("Volume…") { volumePopover.wrappedValue = true }
                Button(model.volume == 0 ? "Unmute" : "Mute") { model.toggleMute() }
            }
            if layout.visibleButtons.contains(.audio) { Menu("Audio") { audioMenuContent } }
            if layout.visibleButtons.contains(.subtitles) { Menu("Subtitles") { subtitleMenuContent } }
            if layout.visibleButtons.contains(.pictureInPicture) {
                Button("Picture in Picture") { model.onTogglePictureInPicture?() }.disabled(!model.canPictureInPicture)
            }
            if layout.visibleButtons.contains(.fullscreen) {
                Button("Full screen") { NSApp.keyWindow?.toggleFullScreen(nil) }
            }
        } label: { railSymbol("ellipsis.circle") }
        .menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize()
        .help("More controls").accessibilityLabel("More controls")
        .popover(isPresented: volumePopover.projectedValue, arrowEdge: .bottom) { volumeControls }
    }

    @ViewBuilder private var audioMenuContent: some View {
        Section("Audio track") {
            ForEach(model.audioTracks) { track in
                Toggle(track.title, isOn: Binding(get: { model.selectedAudioID == track.id }, set: { if $0 { model.chooseAudio(track.id) } }))
            }
        }
        Section("Audio sync · ⇧[ / ⇧]") {
            Text(String(format: "Audio timing: %+.2f s", model.audioDelay))
            Button("Reset audio timing") { model.resetAudioSync() }.disabled(model.audioDelay == 0)
        }
    }

    @ViewBuilder private var subtitleMenuContent: some View {
        Section("Subtitle track") {
            Toggle("Off", isOn: Binding(get: { model.selectedSubtitleID == 0 }, set: { if $0 { model.chooseSubtitle(0) } }))
            ForEach(model.subtitleTracks) { track in
                Toggle(track.title, isOn: Binding(get: { model.selectedSubtitleID == track.id }, set: { if $0 { model.chooseSubtitle(track.id) } }))
            }
        }
        Divider()
        Button("Open subtitle file…") { model.openPanel(subtitles: true) }
        Button("Find subtitles online…") { model.showOnlineSubtitles = true }.disabled(!model.loaded)
        Toggle("Subtitle timing", isOn: $model.showSubtitles)
        Toggle("Visual subtitle sync", isOn: $model.showVisualSubtitleSync)
    }

    private func railSymbol(_ symbol: String) -> some View {
        Image(systemName: symbol).font(.system(size: layout.size.icon)).frame(width: layout.size.button, height: layout.size.button)
    }
    private func railButton(_ symbol: String, help: String, selected: Bool = false, action: @escaping () -> Void) -> some View {
        Button(action: action) { railSymbol(symbol) }
            .buttonStyle(PlayerButtonStyle(selected: selected)).help(help).accessibilityLabel(help)
    }
    private func playbackTimeline(detail: Int) -> some View {
        PlaybackProgressReader(progress: model.playbackProgress, enabled: !model.isFullscreen || model.fullscreenControlsVisible) {
        HStack(spacing: 8) {
            if detail > 0 && layout.timeDisplay != .hidden { Text(clockTime(model.position)).fixedSize() }
            PlaybackSlider(value: model.position, duration: model.duration, media: model.media, previewsEnabled: preferences.timelinePreviews,
                           videoStreamIndex: model.timelineVideoStream, chapters: model.chapters, accent: accent, progressHeight: layout.progressHeight,
                           bookmarks: model.bookmarkList.items,
                           bookmarkActions: TimelineBookmarkActions(clock: { model.bookmarkClock($0) }, jump: { model.jumpToBookmark($0) },
                                                                    add: { model.addBookmark(at: $0) },
                                                                    edit: { model.beginEditingBookmark(at: $0) }, remove: { model.removeBookmark(at: $0) }),
                           intro: model.playbackIntro, outro: model.playbackOutro,
                           onChange: { model.scrub(to: $0) }, onEditingChanged: { model.setScrubbing($0) })
                .frame(minWidth: 48, idealWidth: 140, maxWidth: .infinity).frame(height: 32)
            if detail > 1 && (layout.timeDisplay == .duration || layout.timeDisplay == .remaining) {
                Text(layout.timeDisplay == .remaining ? "−" + clockTime(max(0, model.duration - model.position)) : clockTime(model.duration)).fixedSize()
            }
        }.font(.system(size: 11, design: .monospaced)).foregroundStyle(.secondary)
        }
    }

    private var volumeControls: some View {
        VStack(spacing: 10) {
            HStack {
                Text("Volume").fontWeight(.medium)
                Spacer()
                Text("\(Int(model.volume.rounded()))%").monospacedDigit().foregroundStyle(.secondary)
            }.font(.system(size: 12))
            HStack(spacing: 8) {
                iconButton(model.volume == 0 ? "speaker.slash" : "speaker.wave.2", help: "Mute · M") {
                    model.toggleMute()
                }
                PlayerSlider(value: $model.volume, range: 0...100, accent: accent, label: "Volume level").frame(height: 20)
            }
        }
        .padding(14).frame(width: 220).tint(accent).preferredColorScheme(preferences.colorScheme)
    }

    private func subtitlePanel(isResizing: Bool) -> some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack {
                Text("Subtitle timing").font(.system(size: 15, weight: .semibold))
                Spacer()
                Button { model.showSubtitles = false } label: { Image(systemName: "xmark") }
                    .buttonStyle(SubtitleButtonStyle(iconOnly: true))
                    .help("Close subtitle panel").accessibilityLabel("Close subtitle panel")
            }.padding(.bottom, 4)
            Text("Pause on a spoken line, then match it below.")
                .font(.body).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            Button { model.showVisualSubtitleSync.toggle() } label: {
                Label(model.showVisualSubtitleSync ? "Hide visual timeline" : "Open visual timeline", systemImage: "waveform")
            }.buttonStyle(SubtitleButtonStyle(selected: model.showVisualSubtitleSync)).padding(.top, 8)
            Label(model.selectedTrack?.title ?? "Subtitles off", systemImage: "captions.bubble")
                .font(.body).foregroundStyle(.secondary).lineLimit(2)
                .help(model.selectedTrack?.title ?? "Select a subtitle track in the playback bar")
                .padding(.top, 14).padding(.bottom, 4)
            HStack(spacing: 7) {
                Image(systemName: "magnifyingglass").foregroundStyle(.secondary)
                TextField("Search words in any order", text: $model.search).textFieldStyle(.plain).accessibilityLabel("Find a subtitle line")
                    .focused(subtitleSearchFocused.projectedValue)
                    .help("Matches all words in any order. Punctuation, accents, and capitalization are ignored.")
                if !model.search.isEmpty {
                    Button { model.search = "" } label: { Image(systemName: "xmark.circle.fill") }
                        .buttonStyle(.plain).foregroundStyle(.secondary).accessibilityLabel("Clear search")
                }
            }.font(.system(size: 12)).padding(9)
                .background(.primary.opacity(0.05), in: RoundedRectangle(cornerRadius: 7)).padding(.top, 8)
            SubtitleTranscriptView(rows: model.transcriptRows, activeIDs: model.activeCueIDs,
                currentID: model.currentCueID, selectedID: model.selectedCueID,
                sourceID: "\(model.media?.path ?? ""):\(model.selectedSubtitleID)", search: model.search,
                emptyMessage: model.cues.isEmpty ? model.transcriptStatus : "No matching lines.",
                visible: model.showSubtitles, isResizing: isResizing,
                select: { model.selectedCueID = $0 }, seek: { model.seek($0) })
                .equatable().frame(maxHeight: .infinity)
            hairline.frame(height: 1).padding(.top, 12)
            syncControls.padding(.top, 12)
        }
        .padding(16)
        .background(surface)
    }

    private var syncControls: some View {
        VStack(alignment: .leading, spacing: 12) {
            Button { model.matchSelected() } label: {
                PlaybackProgressReader(progress: model.playbackProgress, enabled: model.showSubtitles) {
                    Label("Match to \(clockTime(model.position))", systemImage: "scope")
                        .monospacedDigit().frame(maxWidth: .infinity)
                }
            }.buttonStyle(SubtitleButtonStyle(prominent: true)).disabled(model.selectedCue == nil)
            if model.hasFirstAnchor {
                Button("Match second point to fix drift") { model.matchSelected(secondPoint: true) }
                    .buttonStyle(SubtitleButtonStyle()).disabled(model.selectedCue == nil)
            }
            HStack {
                VStack(alignment: .leading, spacing: 4) {
                    Text("Subtitle delay").font(.system(size: 11, weight: .medium))
                    Text(String(format: "%+.2f s", model.sync.offset)).font(.system(size: 12, design: .monospaced)).foregroundStyle(accent)
                }
                Spacer()
                Button("−0.1s") { model.nudge(-0.1) }.help("Show earlier · [")
                Button("+0.1s") { model.nudge(0.1) }.help("Show later · ]")
            }.buttonStyle(SubtitleButtonStyle()).disabled(model.selectedTrack == nil)
            HStack {
                Button { model.resetSync() } label: {
                    Text("Reset")
                }.disabled(model.selectedTrack == nil)
                Spacer()
                Menu {
                    Button("Synced SRT…") { model.exportSubtitles() }.disabled(model.cues.isEmpty)
                    Button("Synced ASS/SSA (preserve styling)…") { model.exportSubtitles(preserveStyles: true) }
                        .disabled(!model.canExportStyledSubtitles)
                } label: {
                    Text(model.exportingSubtitles ? "Exporting…" : "Export synced subtitles…")
                        .font(.system(size: 11, weight: .medium))
                }.menuStyle(.borderlessButton).controlSize(.small).tint(.primary).fixedSize()
                    .modifier(SubtitleButtonSurface())
                    .disabled(model.exportingSubtitles || model.selectedTrack == nil)
            }.buttonStyle(SubtitleButtonStyle())
        }
    }
}
