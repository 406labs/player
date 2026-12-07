import SwiftUI
import PlayerCore
import PlayerPresentation

struct HistoryView: View {
    @Bindable var model: PlayerModel
    @ObservedObject var preferences = PlayerPreferences.shared
    private let query = State<String>(initialValue: "")
    private let searchFocused = FocusState<Bool>()
    @Environment(\.accessibilityReduceMotion) private var reduceMotion

    private var searching: Bool { !WordSearch(query.wrappedValue).isEmpty }

    private let toggledFolders = State<Set<URL>>(initialValue: [])

    var body: some View {
        let folders = PlaybackHistoryFolder.groups(in: model.history, query: query.wrappedValue)
        let resultCount = folders.reduce(0) { $0 + $1.entries.count }
        return ScrollView {
            VStack(alignment: .leading, spacing: 28) {
                HStack(alignment: .firstTextBaseline) {
                    Text("History").font(.system(size: 28, weight: .semibold))
                    Text(searching ? "\(resultCount) of \(model.history.count) files" : "\(model.history.count) \(model.history.count == 1 ? "file" : "files")")
                        .font(.system(size: 12)).foregroundStyle(.secondary)
                    Spacer()
                    historyIconButton("trash", label: "Clear all history") { model.clearHistory() }
                }

                HStack(spacing: 8) {
                    Image(systemName: "magnifyingglass").foregroundStyle(.secondary)
                    TextField("Search history · words in any order", text: query.projectedValue)
                        .textFieldStyle(.plain).accessibilityLabel("Search history")
                        .focused(searchFocused.projectedValue)
                        .help("Search shows, episodes, chapters, filenames, and folders using words in any order.")
                    if !query.wrappedValue.isEmpty {
                        Button { query.wrappedValue = "" } label: { Image(systemName: "xmark.circle.fill") }
                            .buttonStyle(.plain).foregroundStyle(.secondary).accessibilityLabel("Clear history search")
                    }
                }
                .font(.system(size: 13)).padding(11)
                .background(.primary.opacity(0.05), in: RoundedRectangle(cornerRadius: 8))

                if folders.isEmpty {
                    VStack(spacing: 8) {
                        Text("No matching files").font(.system(size: 16, weight: .medium))
                        Text("Try fewer words or a different filename or folder.")
                            .font(.body).foregroundStyle(.secondary)
                        Button("Clear search") { query.wrappedValue = "" }.buttonStyle(.bordered).padding(.top, 6)
                    }.frame(maxWidth: .infinity).padding(.vertical, 32)
                }

                LazyVStack(alignment: .leading, spacing: 16) {
                    ForEach(folders) { group in
                        folderCard(group)
                    }
                }
            }
            .frame(maxWidth: 960).padding(32).frame(maxWidth: .infinity)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(preferences.canvas)
        .onAppear { searchFocused.wrappedValue = true }
        .onChange(of: query.wrappedValue) { toggledFolders.wrappedValue.removeAll() }
    }

    private func dayTitle(_ date: Date) -> String {
        if Calendar.current.isDateInToday(date) { return "Today" }
        if Calendar.current.isDateInYesterday(date) { return "Yesterday" }
        return date.formatted(.dateTime.month(.wide).day().year())
    }

    private func folderCard(_ folder: PlaybackHistoryFolder) -> some View {
        let entry = folder.lastPlayed
        let title = entry.cardTitle
        let expanded = toggledFolders.wrappedValue.contains(folder.id)
        let playLabel = entry.isFinished ? "Play Next File" : "Continue Watching"
        let shape = RoundedRectangle(cornerRadius: 16, style: .continuous)
        return VStack(spacing: 0) {
            PosterRowLayout(showsPoster: preferences.onlineHistoryThumbnails) {
                HistoryArtwork(entry: entry).id(entry.url)
                TVmazeCardScope(entry: entry) { tv in
                VStack(alignment: .leading, spacing: 13) {
                    VStack(alignment: .leading, spacing: 4) {
                        HStack(alignment: .center) {
                            HStack(alignment: .center, spacing: 10) {
                                Text(title.show).font(.system(size: 24, weight: .semibold, design: .rounded))
                                    .lineLimit(2).help(folder.id.path)
                                TVmazeSeasonBadge(progress: tv.progress, preferences: preferences)
                                TVmazeInfoButton(entry: entry, preferences: preferences)
                            }
                            Spacer(minLength: 12)
                            Text(dayTitle(entry.lastPlayed)).font(.caption).foregroundStyle(.secondary)
                            historyIconButton("trash", label: "Remove this folder from history") {
                                model.removeHistoryFolder(folder.id)
                            }
                            .historySmokeMarker("removeFolder.\(entry.id)")
                        }
                        TVmazeEpisodeLine(base: title.episode, chapter: entry.chapterTitle,
                                          episodeName: preferences.tvmazeEpisodeDetails ? tv.episode?.name : nil)
                            .help(entry.url.lastPathComponent)
                        TVmazeCardNotes(data: tv, preferences: preferences)
                        Button {
                            if !model.openFolderInFinder(folder.id) { model.notice = "Could not open \(folder.id.path) in Finder." }
                        } label: {
                            HStack(spacing: 5) {
                                Image(systemName: "folder")
                                Text((folder.id.path as NSString).abbreviatingWithTildeInPath)
                                    .underline(pattern: .dot).lineLimit(1).truncationMode(.middle)
                                Image(systemName: "arrow.up.right.square")
                            }.font(.caption).foregroundStyle(.secondary).contentShape(Rectangle())
                        }
                        .buttonStyle(.plain).help("Open \(folder.id.path) in Finder")
                        .accessibilityLabel("Open \(folder.id.path) in Finder")
                        .historySmokeMarker("finder.\(entry.id)")
                    }

                    VStack(spacing: 5) {
                        if entry.duration > 0 { progress(position: entry.position, duration: entry.duration) }
                        HStack {
                            Text(entry.duration > 0 ? "\(clockTime(entry.position)) / \(clockTime(entry.duration))" : clockTime(entry.position))
                                .monospacedDigit()
                            if let count = entry.bookmarkCount, count > 0 {
                                Label("\(count)", systemImage: "bookmark.fill").labelStyle(.titleAndIcon)
                                    .help(count == 1 ? "1 bookmark" : "\(count) bookmarks")
                                    .accessibilityLabel(count == 1 ? "1 bookmark" : "\(count) bookmarks")
                            }
                            Spacer()
                            if entry.isFinished { Label("Finished", systemImage: "checkmark.circle.fill") }
                            else if entry.duration > 0 { Text("\(entry.percent)% watched") }
                        }.font(.caption).foregroundStyle(.secondary)
                    }

                    HStack(spacing: 12) {
                        Button { model.continueWatching(folder) } label: {
                            Label(playLabel, systemImage: entry.isFinished ? "forward.end.fill" : "play.fill")
                                .padding(.horizontal, 13).frame(height: 32)
                        }
                        .buttonStyle(PlayerButtonStyle(prominent: true))
                        .historySmokeMarker("\(playLabel).\(entry.id)")
                        .accessibilityLabel("\(playLabel) in \(title.show)")
                        .help(entry.isFinished ? "Play the file after \(entry.url.lastPathComponent)" : "Resume \(entry.url.lastPathComponent)")
                        Button {
                            withAnimation(reduceMotion ? nil : .easeOut(duration: 0.16)) {
                                toggledFolders.wrappedValue.formSymmetricDifference([folder.id])
                            }
                        } label: {
                            HStack(spacing: 6) {
                                Text(expanded ? "Hide Files" : "See Files")
                                Image(systemName: expanded ? "chevron.up" : "chevron.down").font(.caption2.bold())
                            }.padding(.horizontal, 10).frame(height: 32)
                        }
                        .buttonStyle(PlayerButtonStyle(outlined: true))
                        .historySmokeMarker("files.\(entry.id)")
                        .accessibilityValue(expanded ? "Expanded" : "Collapsed")
                    }.font(.system(size: 12, weight: .semibold))
                }
                .padding(.horizontal, 22).padding(.vertical, 17)
                }
            }
            if expanded {
                Divider()
                HistoryFolderFiles(anchor: entry.url, history: model.history.filter {
                    $0.url.deletingLastPathComponent().standardizedFileURL == folder.id
                }) { url, history, record in
                    historyRow(url, history, record, lastPlayed: entry)
                }
            } else if searching {
                Divider()
                VStack(spacing: 0) {
                    ForEach(folder.entries) { match in historyRow(match.url, match, nil, lastPlayed: entry) }
                }.padding(.horizontal, 16).padding(.vertical, 5)
            }
        }
        .background(.primary.opacity(0.035))
        .background(preferences.surface)
        .clipShape(shape)
        .shadow(color: .black.opacity(0.07), radius: 5, y: 2)
        .overlay(shape.strokeBorder(.primary.opacity(0.13)).allowsHitTesting(false))
    }

    private func historyRow(_ url: URL, _ entry: PlaybackHistoryEntry?, _ record: PlaybackRecord?,
                            lastPlayed: PlaybackHistoryEntry) -> some View {
        let available = entry?.isAvailable ?? true
        let position = entry?.position ?? record?.position ?? 0
        let duration = entry?.duration ?? record?.duration ?? 0
        let percent = WatchProgress.percent(position: position, duration: duration) ?? 0
        let finished = percent == 100
        let latest = entry?.id == lastPlayed.id
        let filename = url.deletingPathExtension().lastPathComponent
        let action = finished ? "Play again" : position >= 1 ? "Continue" : "Play"
        let symbol = !available ? "externaldrive.badge.questionmark" : finished ? "checkmark.circle.fill" : position >= 1 ? "play.circle.fill" : "circle"
        let bookmarks = record?.bookmarks ?? []
        let bookmarkCount = record == nil ? entry?.bookmarkCount ?? 0 : bookmarks.count
        return HStack(spacing: 4) {
            Button { model.open(url) } label: {
                HStack(spacing: 10) {
                    Image(systemName: symbol).frame(width: 18)
                        .foregroundStyle(latest ? accent : Color.secondary)
                    Text(PlaybackHistoryEntry.fileTitle(url, inShow: lastPlayed.cardTitle.show))
                        .font(.system(size: 13, weight: latest ? .semibold : .regular))
                        .foregroundStyle(.primary)
                        .lineLimit(1).truncationMode(.middle)
                    if latest {
                        Text("Last played").font(.caption).foregroundStyle(.secondary)
                    }
                    Spacer(minLength: 8)
                    if bookmarkCount > 0 {
                        Label("\(bookmarkCount)", systemImage: "bookmark.fill").labelStyle(.titleAndIcon).monospacedDigit()
                            .accessibilityLabel(bookmarkCount == 1 ? "1 bookmark" : "\(bookmarkCount) bookmarks")
                    }
                    if !available {
                        Text("Unavailable")
                    } else if position >= 1 && !finished {
                        if duration > 0 {
                            progress(position: position, duration: duration).frame(width: 54)
                            Text("\(percent)%").monospacedDigit()
                        } else {
                            Text(clockTime(position)).monospacedDigit()
                        }
                    } else if let entry {
                        Text(dayTitle(entry.lastPlayed))
                    } else if finished {
                        Text("Watched")
                    }
                }
                .font(.caption).foregroundStyle(.secondary)
                .padding(.horizontal, 8).frame(height: 34).contentShape(Rectangle())
            }
            .buttonStyle(PlayerButtonStyle()).disabled(!available)
            .help(available ? "\(action) · \(url.lastPathComponent)" : "File unavailable · \(url.path)")
            .accessibilityLabel("\(action) \(filename)")
            .historySmokeMarker("file.\(url.path)")
            Menu {
                fileMenu(url, entry: entry, available: available, bookmarks: bookmarks)
            } label: {
                Image(systemName: "ellipsis").frame(width: 24, height: 26)
            }
            .menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize()
            .accessibilityLabel("Options for \(filename)").help("File options")
        }
        .padding(.horizontal, 4)
        .background(latest ? accent.opacity(0.07) : .clear, in: RoundedRectangle(cornerRadius: 6))
        .contextMenu { fileMenu(url, entry: entry, available: available, bookmarks: bookmarks) }
    }

    @ViewBuilder
    private func fileMenu(_ url: URL, entry: PlaybackHistoryEntry?, available: Bool, bookmarks: [Bookmark] = []) -> some View {
        if !bookmarks.isEmpty {
            Menu("Open at Bookmark") {
                ForEach(bookmarks, id: \.time) { bookmark in
                    Button(bookmark.label.map { "\(clockTime(bookmark.time))  \($0)" } ?? clockTime(bookmark.time)) {
                        model.open(url, at: bookmark.time)
                    }
                }
            }.disabled(!available)
        }
        Button("Show in Finder") { NSWorkspace.shared.activateFileViewerSelecting([url]) }.disabled(!available)
        if let entry {
            Button("Remove from History") { model.removeHistory(entry) }
        }
    }

    private func progress(position: Double, duration: Double) -> some View {
        let percent = WatchProgress.percent(position: position, duration: duration) ?? 0
        let fill = percent == 100 ? Color.secondary.opacity(0.5) : preferences.accentColor
        return GeometryReader { geometry in
            Capsule().fill(.primary.opacity(0.09))
                .overlay(alignment: .leading) {
                    Capsule().fill(fill)
                        .frame(width: geometry.size.width * (percent == 100 ? 1 : min(1, max(0, position / max(duration, 1)))))
                }
        }
        .frame(height: 4)
        .accessibilityLabel("\(percent) percent watched")
    }

    private func historyIconButton(_ symbol: String, label: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: symbol).font(.system(size: 12)).frame(width: 28, height: 28)
        }
        .buttonStyle(HistoryIconButtonStyle()).help(label).accessibilityLabel(label)
    }
}

private struct HistoryFolderFile: Identifiable, Sendable {
    let id: URL
    let record: PlaybackRecord

    static func load(beside anchor: URL) async throws -> [Self] {
        let store = RecordStore()
        return try FolderQueue(current: anchor).files.map { url in
            try Task.checkCancellation()
            return Self(id: url, record: store.load(for: url))
        }
    }
}

private struct HistoryFolderFiles<Row: View>: View {
    let anchor: URL
    let history: [PlaybackHistoryEntry]
    let row: (URL, PlaybackHistoryEntry?, PlaybackRecord?) -> Row
    private let files = State<[HistoryFolderFile]?>(initialValue: nil)
    private let readError = State<String?>(initialValue: nil)

    var body: some View {
        let entries = Dictionary(grouping: history, by: { $0.url.standardizedFileURL })
        return LazyVStack(spacing: 0) {
            if let files = files.wrappedValue {
                let present = Set(files.map(\.id))
                let missing = history.filter { !present.contains($0.url.standardizedFileURL) }
                HStack(spacing: 6) {
                    Text("Folder files").font(.system(size: 12, weight: .semibold))
                    Text("\(files.count + missing.count)").font(.caption.monospacedDigit()).foregroundStyle(.secondary)
                    Spacer()
                }.padding(.horizontal, 12).padding(.bottom, 5)
                ForEach(files) { file in row(file.id, entries[file.id]?.first, file.record) }
                // Disconnected or moved files can still be removed from history.
                ForEach(missing) { entry in
                    row(entry.url, entry, nil)
                }
                if let error = readError.wrappedValue {
                    Text(error).font(.caption).foregroundStyle(.secondary).padding(8)
                }
            } else {
                ProgressView("Loading folder…").controlSize(.small).padding(8)
            }
        }
        .padding(.horizontal, 14).padding(.vertical, 10)
        .task(id: anchor) {
            do {
                let listing = try await HistoryFolderFile.load(beside: anchor)
                try Task.checkCancellation()
                readError.wrappedValue = nil
                files.wrappedValue = listing
            } catch {
                guard !Task.isCancelled else { return }
                readError.wrappedValue = "Could not read this folder: \(error.localizedDescription)"
                files.wrappedValue = []
            }
        }
    }

}

struct HistoryArtwork: View {
    let entry: PlaybackHistoryEntry
    private let onlineThumbnail: (PlaybackHistoryEntry) async throws -> Data?
    private let onlineStill: (PlaybackHistoryEntry) async throws -> Data?
    private let still = State<NSImage?>(initialValue: nil)
    private let remote = State<NSImage?>(initialValue: nil)
    private let episodeStill = State<NSImage?>(initialValue: nil)
    @ObservedObject private var preferences: PlayerPreferences

    init(entry: PlaybackHistoryEntry, preferences: PlayerPreferences = .shared,
         onlineThumbnail: ((PlaybackHistoryEntry) async throws -> Data?)? = nil,
         onlineStill: ((PlaybackHistoryEntry) async throws -> Data?)? = nil) {
        self.entry = entry
        self.preferences = preferences
        self.onlineThumbnail = onlineThumbnail ?? { [preferences] entry in
            try await TVmazeService.shared.poster(for: entry, options: await MainActor.run { preferences.tvmazeOptions })
        }
        self.onlineStill = onlineStill ?? { [preferences] entry in
            try await TVmazeService.shared.episodeStill(for: entry, options: await MainActor.run { preferences.tvmazeOptions })
        }
    }

    private struct LookupKey: Hashable { var enabled: Bool; var highResolution: Bool; var aliases: Bool; var revision: Int }

    var body: some View {
        let online = preferences.onlineHistoryThumbnails
        let stills = preferences.tvmazeEpisodeStills
        Rectangle()
            .fill(LinearGradient(colors: [preferences.accentColor, preferences.surface, preferences.accentColor.opacity(0.65)],
                                 startPoint: .topLeading, endPoint: .bottomTrailing))
            .overlay {
                GeometryReader { bounds in
                    if online, let poster = remote.wrappedValue {
                        Image(nsImage: poster).resizable().scaledToFit()
                            .frame(width: bounds.size.width, height: bounds.size.height)
                            .background(preferences.surface)
                    } else if stills, let episode = episodeStill.wrappedValue {
                        Image(nsImage: episode).resizable().scaledToFill()
                            .frame(width: bounds.size.width, height: bounds.size.height)
                    } else if let image = still.wrappedValue {
                        Image(nsImage: image).resizable().scaledToFill()
                            .frame(width: bounds.size.width, height: bounds.size.height)
                    } else {
                        Image(systemName: "film.stack")
                            .font(.system(size: 44, weight: .thin))
                            .foregroundStyle(.primary.opacity(0.5))
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                }.clipped()
            }
            .accessibilityHidden(true)
            .task(id: LookupKey(enabled: online, highResolution: preferences.tvmazeHighResolutionPosters,
                                aliases: preferences.tvmazeAlternateTitles, revision: preferences.tvmazeMatchRevision)) {
                remote.wrappedValue = nil
                guard online else { return }
                if let data = try? await onlineThumbnail(entry), !Task.isCancelled {
                    remote.wrappedValue = NSImage(data: data)
                }
            }
            .task(id: LookupKey(enabled: stills, highResolution: false, aliases: preferences.tvmazeAlternateTitles,
                                revision: preferences.tvmazeMatchRevision)) {
                episodeStill.wrappedValue = nil
                guard stills else { return }
                if let data = try? await onlineStill(entry), !Task.isCancelled {
                    episodeStill.wrappedValue = NSImage(data: data)
                }
            }
            .task(id: entry) {
                still.wrappedValue = nil
                let sample = entry.position > 1 && !entry.isFinished ? entry.position : entry.duration * 0.3
                let image = await TimelinePreviewProvider.historyStill(media: entry.url, time: sample)
                if !Task.isCancelled { still.wrappedValue = image }
            }
    }
}

struct HistoryIconButtonStyle: ButtonStyle {
    @Environment(\.isEnabled) private var enabled

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .foregroundStyle(.secondary)
            .background(.primary.opacity(configuration.isPressed ? 0.12 : 0.045), in: RoundedRectangle(cornerRadius: 6))
            .overlay(RoundedRectangle(cornerRadius: 6).stroke(.primary.opacity(0.08)))
            .contentShape(RoundedRectangle(cornerRadius: 6))
            .opacity(enabled ? 1 : 0.35)
    }
}
