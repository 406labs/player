import SwiftUI
import PlayerCore

struct EpisodeSidebar: View {
    @ObservedObject var model: PlayerModel
    @ObservedObject var visibility: HUDVisibility
    @ObservedObject private var preferences = PlayerPreferences.shared
    private var query = State(initialValue: "")

    var body: some View {
        PlaybackProgressReader(progress: model.playbackProgress, enabled: visibility.isVisible || visibility.isAnimating) {
            sidebarContent
        }
    }
    private var sidebarContent: some View {
        SubtitlePanePresentation(visibility: visibility, axis: .horizontal, leading: true, width: 281) {
            HStack(spacing: 0) {
                GeometryReader { geometry in
                    ScrollViewReader { reader in
                        VStack(alignment: .leading, spacing: 0) {
                            HStack {
                                Label("Episodes", systemImage: "list.bullet.rectangle").font(.headline)
                                Spacer()
                                Button { model.refreshEpisodes() } label: { Image(systemName: "arrow.clockwise") }
                                    .help("Refresh folder").accessibilityLabel("Refresh episode folder")
                                Button { model.showEpisodes = false } label: { Image(systemName: "xmark") }
                                    .help("Close episodes · ⌘ E").accessibilityLabel("Close episodes")
                            }.buttonStyle(SubtitleButtonStyle(iconOnly: true)).padding([.horizontal, .top], 12)
                            Text(model.media?.deletingLastPathComponent().lastPathComponent ?? "Current folder")
                                .font(.caption).foregroundStyle(.secondary).lineLimit(1)
                                .padding(.horizontal, 12).padding(.top, 6)
                            HStack(spacing: 6) {
                                Image(systemName: "magnifyingglass").foregroundStyle(.secondary)
                                TextField("Search episodes", text: query.projectedValue).textFieldStyle(.plain)
                                    .accessibilityLabel("Search episodes")
                                if !query.wrappedValue.isEmpty {
                                    Button { query.wrappedValue = "" } label: { Image(systemName: "xmark.circle.fill") }
                                        .buttonStyle(.plain).accessibilityLabel("Clear episode search")
                                }
                            }.padding(8).background(Color.primary.opacity(0.05), in: RoundedRectangle(cornerRadius: 7))
                                .padding(12)
                            Divider()
                            ScrollView {
                                LazyVStack(spacing: 4) {
                                    ForEach(model.episodes(matching: query.wrappedValue), id: \.self) { url in
                                        episode(url).id(url)
                                    }
                                    if model.episodes(matching: query.wrappedValue).isEmpty {
                                        Text("No matching episodes").font(.callout).foregroundStyle(.secondary).padding(20)
                                    }
                                }.padding(8)
                            }
                            Divider()
                            HStack {
                                Text("\(model.folderQueue?.files.count ?? 0) files").foregroundStyle(.secondary)
                                if model.episodesLoading { ProgressView().controlSize(.small) }
                                Spacer()
                                Button("Current episode") {
                                    query.wrappedValue = ""
                                    DispatchQueue.main.async { if let media = model.media { reader.scrollTo(media, anchor: .center) } }
                                }.buttonStyle(SubtitleButtonStyle()).help("Show the playing episode")
                            }.font(.caption).padding(10)
                            if let error = model.episodesError {
                                Text(error).font(.caption).foregroundStyle(.secondary).padding(10)
                            }
                        }.frame(height: geometry.size.height)
                        .onChange(of: visibility.progress) { _, progress in
                            if progress == 1, query.wrappedValue.isEmpty, let media = model.media { reader.scrollTo(media, anchor: .center) }
                        }
                        .onChange(of: model.media) { _, media in
                            if visibility.isVisible, query.wrappedValue.isEmpty, let media { reader.scrollTo(media, anchor: .center) }
                        }
                    }
                }.frame(width: 280)
                Color.primary.opacity(0.09).frame(width: 1)
            }.background(preferences.surface)
        }
        .onChange(of: model.media?.deletingLastPathComponent()) { _, _ in query.wrappedValue = "" }
    }

    private func episode(_ url: URL) -> some View {
        let current = model.media == url
        let record = model.episodeRecords[url] ?? PlaybackRecord()
        let position = current && model.loaded ? model.position : record.position
        let duration = current && model.loaded ? model.duration : record.duration
        let percent = WatchProgress.percent(position: position, duration: duration) ?? 0
        let finished = percent == 100
        let status = finished ? "Watched" : percent > 0 ? "\(clockTime(position)) / \(clockTime(duration))" : "Not started"
        return Button { model.openEpisode(url) } label: {
            HStack(alignment: .top, spacing: 10) {
                Image(systemName: current ? (model.paused ? "pause.fill" : "play.fill") : finished ? "checkmark.circle.fill" : "play.circle")
                    .foregroundStyle(current || finished ? preferences.accentColor : Color.secondary)
                    .frame(width: 18).padding(.top, 2)
                VStack(alignment: .leading, spacing: 5) {
                    Text(url.deletingPathExtension().lastPathComponent).font(.system(size: 12, weight: current ? .semibold : .regular))
                        .lineLimit(2).multilineTextAlignment(.leading)
                    HStack {
                        Text(current ? "Current · \(status)" : status)
                        Spacer(minLength: 2)
                        if percent > 0 { Text("\(percent)%").monospacedDigit() }
                    }.font(.system(size: 10)).foregroundStyle(.secondary)
                    if percent > 0 {
                        GeometryReader { geometry in
                            Capsule().fill(Color.primary.opacity(0.09))
                                .overlay(alignment: .leading) { Capsule().fill(preferences.accentColor).frame(width: geometry.size.width * Double(percent) / 100) }
                        }.frame(height: 3)
                    }
                }
            }.padding(10).frame(maxWidth: .infinity, alignment: .leading)
                .background(current ? preferences.accentColor.opacity(0.12) : Color.primary.opacity(0.025), in: RoundedRectangle(cornerRadius: 8))
                .overlay(RoundedRectangle(cornerRadius: 8).strokeBorder(current ? preferences.accentColor.opacity(0.45) : Color.clear))
                .contentShape(Rectangle())
        }.buttonStyle(.plain).accessibilityLabel("\(url.deletingPathExtension().lastPathComponent), \(current ? "current episode, " : "")\(status)")
            .help(url.lastPathComponent + (current ? " · Current episode" : finished ? " · Play again" : percent > 0 ? " · Resume playback" : " · Play"))
    }
}
