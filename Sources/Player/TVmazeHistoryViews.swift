import SwiftUI
import PlayerCore
import PlayerPresentation

/// A TVmaze image fetched through the shared cache. It fills whatever frame it is given.
struct TVmazeRemoteImage: View {
    let link: String?
    var circular = false
    private let image = State<NSImage?>(initialValue: nil)

    init(link: String?, circular: Bool = false) { self.link = link; self.circular = circular }

    var body: some View {
        // The clear base takes the proposed size, so the fill crops to it instead of overflowing.
        Color.clear
            .overlay {
                if let image = image.wrappedValue {
                    Image(nsImage: image).resizable().scaledToFill()
                } else {
                    Rectangle().fill(.primary.opacity(0.07))
                }
            }
            .clipShape(RoundedRectangle(cornerRadius: circular ? 100 : 5, style: circular ? .circular : .continuous))
            .accessibilityHidden(true)
            .task(id: link) {
                image.wrappedValue = nil
                guard let data = try? await TVmazeService.shared.image(link), !Task.isCancelled else { return }
                image.wrappedValue = NSImage(data: data)
            }
    }
}

struct TVmazeCardData: Equatable {
    var show: TVmazeShow?
    var episode: TVmazeEpisode?
    var progress: SeasonProgress?
    var missing: [EpisodeRef] = []
}

/// Loads what TVmaze knows about a card's series and episode, then hands it to the card's content.
struct TVmazeCardScope<Content: View>: View {
    let entry: PlaybackHistoryEntry
    @ObservedObject var preferences: PlayerPreferences
    private let content: (TVmazeCardData) -> Content
    private let data = State(initialValue: TVmazeCardData())

    init(entry: PlaybackHistoryEntry, preferences: PlayerPreferences = .shared, @ViewBuilder content: @escaping (TVmazeCardData) -> Content) {
        self.entry = entry; self.preferences = preferences; self.content = content
    }

    private struct LoadKey: Hashable {
        var url: URL; var lastPlayed: Date; var finished: Bool
        var details: Bool; var progress: Bool; var missing: Bool; var aliases: Bool; var revision: Int
    }

    private var key: LoadKey {
        LoadKey(url: entry.url, lastPlayed: entry.lastPlayed, finished: entry.isFinished, details: preferences.tvmazeEpisodeDetails,
                progress: preferences.tvmazeSeasonProgress, missing: preferences.tvmazeMissingEpisodes,
                aliases: preferences.tvmazeAlternateTitles, revision: preferences.tvmazeMatchRevision)
    }

    var body: some View {
        content(data.wrappedValue)
            .task(id: key) {
                guard preferences.tvmazeNeedsEpisodes else { data.wrappedValue = TVmazeCardData(); return }
                let loaded = await Self.load(entry: entry, preferences: preferences)
                if !Task.isCancelled { data.wrappedValue = loaded }
            }
    }

    private static func load(entry: PlaybackHistoryEntry, preferences: PlayerPreferences) async -> TVmazeCardData {
        guard let query = TVmazeQuery(entry: entry),
              let found = try? await TVmazeService.shared.catalog(for: query, options: preferences.tvmazeOptions) else { return TVmazeCardData() }
        var result = TVmazeCardData(show: found.show)
        if let season = query.season, let number = query.episode {
            result.episode = found.catalog.episode(EpisodeRef(season: season, number: number))
        }
        guard preferences.tvmazeSeasonProgress || preferences.tvmazeMissingEpisodes else { return result }
        let anchor = entry.url, title = query.title, catalog = found.catalog, season = query.season
        let folder = await Task.detached(priority: .utility) { () -> (progress: SeasonProgress?, missing: [EpisodeRef])? in
            guard let files = try? FolderQueue(current: anchor).files else { return nil }
            let store = RecordStore()
            var finished = Set<URL>()
            for file in files {
                if Task.isCancelled { return nil }
                let record = store.load(for: file)
                if WatchProgress.percent(position: record.position, duration: record.duration) == 100 { finished.insert(file) }
            }
            let seasons = catalog.seasonProgress(files: files, finished: finished, showTitle: title)
            return (seasons.first { $0.season == season } ?? seasons.last, catalog.missing(in: files, showTitle: title))
        }.value
        result.progress = folder?.progress
        result.missing = folder?.missing ?? []
        return result
    }
}

/// "Season 7 · Episode 14 · Pulling the Goalie", with the chapter after it when the file has one.
struct TVmazeEpisodeLine: View {
    let base: String
    let chapter: String?
    let episodeName: String?

    var body: some View {
        var line = Text(base)
        if let episodeName, !episodeName.isEmpty {
            line = line + Text("  ·  ") + Text(episodeName).foregroundStyle(.primary).fontWeight(.semibold)
        }
        if let chapter, !chapter.isEmpty { line = line + Text("  ·  \(chapter)") }
        return line.font(.system(size: 13, weight: .medium)).foregroundStyle(.secondary).lineLimit(2)
    }
}

/// Season progress beside the series title.
struct TVmazeSeasonBadge: View {
    let progress: SeasonProgress?
    @ObservedObject var preferences: PlayerPreferences

    var body: some View {
        if preferences.tvmazeSeasonProgress, let progress {
            let complete = progress.watched >= progress.total
            HStack(spacing: 4) {
                if complete { Image(systemName: "checkmark").font(.system(size: 9, weight: .bold)) }
                Text("Season \(progress.season) · \(progress.watched) of \(progress.total) watched")
            }
            .font(.caption.weight(.medium)).foregroundStyle(complete ? preferences.accentColor : .secondary)
            .padding(.horizontal, 8).padding(.vertical, 3)
            .background(.primary.opacity(0.07), in: Capsule())
            .fixedSize()
            .help("Finished episodes out of the aired episodes in this season")
        }
    }
}

/// The episode summary and any missing episodes.
struct TVmazeCardNotes: View {
    let data: TVmazeCardData
    @ObservedObject var preferences: PlayerPreferences

    var body: some View {
        VStack(alignment: .leading, spacing: 5) {
            if preferences.tvmazeEpisodeDetails, let summary = data.episode?.plainSummary {
                Text(summary).font(.caption).foregroundStyle(.secondary).lineLimit(2).help(summary)
            }
            if preferences.tvmazeMissingEpisodes, !data.missing.isEmpty {
                let shown = data.missing.prefix(6).map(\.label).joined(separator: ", ")
                let extra = data.missing.count > 6 ? " +\(data.missing.count - 6) more" : ""
                Label("Missing \(shown)\(extra)", systemImage: "exclamationmark.triangle")
                    .font(.caption).foregroundStyle(.orange).lineLimit(2)
                    .help("Aired episodes not in this folder: " + data.missing.map(\.label).joined(separator: ", "))
            }
        }.frame(maxWidth: .infinity, alignment: .leading)
    }
}

/// Puts the poster beside the card's text, as wide as a poster needs to be to fill the card's height.
struct PosterRowLayout: Layout {
    var showsPoster: Bool
    private let minimumWidth: CGFloat = 132, maximumWidth: CGFloat = 230, ratio: CGFloat = 0.7, fixedWidth: CGFloat = 190

    private func solve(_ width: CGFloat, _ content: LayoutSubview) -> (artwork: CGFloat, height: CGFloat) {
        var artwork = showsPoster ? minimumWidth : fixedWidth
        var height = content.sizeThatFits(ProposedViewSize(width: width - artwork, height: nil)).height
        guard showsPoster else { return (artwork, height) }
        // Text reflows as the poster widens, so settle in a couple of passes.
        for _ in 0..<3 {
            artwork = min(maximumWidth, max(minimumWidth, height * ratio))
            height = content.sizeThatFits(ProposedViewSize(width: width - artwork, height: nil)).height
        }
        return (min(maximumWidth, max(minimumWidth, height * ratio)), height)
    }

    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        guard subviews.count == 2 else { return .zero }
        let width = proposal.width ?? 700
        return CGSize(width: width, height: solve(width, subviews[1]).height)
    }

    func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        guard subviews.count == 2 else { return }
        let (artwork, height) = solve(bounds.width, subviews[1])
        subviews[0].place(at: bounds.origin, anchor: .topLeading, proposal: ProposedViewSize(width: artwork, height: height))
        subviews[1].place(at: CGPoint(x: bounds.minX + artwork, y: bounds.minY), anchor: .topLeading,
                          proposal: ProposedViewSize(width: bounds.width - artwork, height: height))
    }
}

/// One small button beside the series title: what TVmaze matched, its details, and a way to correct it.
struct TVmazeInfoButton: View {
    let entry: PlaybackHistoryEntry
    @ObservedObject var preferences: PlayerPreferences
    private let showingDetails = State(initialValue: false)
    private let choosingShow = State(initialValue: false)
    private let pinned = State(initialValue: false)

    init(entry: PlaybackHistoryEntry, preferences: PlayerPreferences = .shared) {
        self.entry = entry; self.preferences = preferences
    }

    var body: some View {
        if preferences.tvmazeLookupsEnabled, let query = TVmazeQuery(entry: entry) {
            Button { showingDetails.wrappedValue = true } label: {
                Image(systemName: preferences.tvmazeSeriesDetails ? "info.circle" : "tv").font(.system(size: 13))
                    .frame(width: 22, height: 22).contentShape(Rectangle())
            }
            .buttonStyle(.plain).foregroundStyle(.secondary)
            .help(preferences.tvmazeSeriesDetails ? "Series details from TVmaze" : "TVmaze match")
            .accessibilityLabel("TVmaze series")
            .popover(isPresented: showingDetails.projectedValue, arrowEdge: .bottom) {
                TVmazeDetailsView(query: query, preferences: preferences, pinned: pinned.wrappedValue) {
                    showingDetails.wrappedValue = false
                    DispatchQueue.main.async { choosingShow.wrappedValue = true }
                } onReset: {
                    showingDetails.wrappedValue = false
                    Task {
                        await TVmazeService.shared.setOverride(nil, for: query)
                        preferences.tvmazeMatchesChanged()
                    }
                }
            }
            .task(id: preferences.tvmazeMatchRevision) { pinned.wrappedValue = await TVmazeService.shared.hasOverride(for: query) }
            .sheet(isPresented: choosingShow.projectedValue) { TVmazeShowPicker(query: query, preferences: preferences) }
        }
    }
}

struct TVmazeDetailsView: View {
    let query: TVmazeQuery
    @ObservedObject var preferences: PlayerPreferences
    let pinned: Bool
    let onChoose: () -> Void
    let onReset: () -> Void
    private let show = State<TVmazeShow?>(initialValue: nil)
    private let cast = State<[TVmazeCastMember]>(initialValue: [])
    private let state = State(initialValue: "Loading…")
    private let detailsHeight = State<CGFloat>(initialValue: 0)

    init(query: TVmazeQuery, preferences: PlayerPreferences = .shared, pinned: Bool = false,
         onChoose: @escaping () -> Void = {}, onReset: @escaping () -> Void = {}) {
        self.query = query; self.preferences = preferences; self.pinned = pinned
        self.onChoose = onChoose; self.onReset = onReset
    }

    /// Tallest the scrolling part gets, so the popover always fits on screen; the buttons below it stay put.
    static let maxDetailsHeight: CGFloat = 420

    var body: some View {
        VStack(spacing: 0) {
            ScrollView {
                details.padding(16)
                    .onGeometryChange(for: CGFloat.self) { $0.size.height } action: { detailsHeight.wrappedValue = $0 }
            }
            .scrollBounceBehavior(.basedOnSize)
            .frame(height: min(detailsHeight.wrappedValue, Self.maxDetailsHeight))
            Divider()
            HStack {
                Text(pinned ? "You chose this show." : "Not the right show?").font(.caption).foregroundStyle(.secondary)
                Spacer()
                if pinned { Button("Use Automatic Match", action: onReset).controlSize(.small) }
                Button("Choose Show…", action: onChoose).controlSize(.small)
            }
            .padding(.horizontal, 16).padding(.vertical, 12)
        }
        .frame(width: 380)
        .task(id: preferences.tvmazeMatchRevision) {
            do {
                guard let found = try await TVmazeService.shared.show(for: query, matchAliases: preferences.tvmazeAlternateTitles) else {
                    state.wrappedValue = "TVmaze has no confident match for “\(query.title)”."; return
                }
                show.wrappedValue = found
                if preferences.tvmazeCast { cast.wrappedValue = (try? await TVmazeService.shared.cast(of: found)) ?? [] }
            } catch is CancellationError {
            } catch { state.wrappedValue = "Could not reach TVmaze." }
        }
    }

    @ViewBuilder private var details: some View {
        VStack(alignment: .leading, spacing: 12) {
            if let show = show.wrappedValue {
                HStack(alignment: .top, spacing: 12) {
                    TVmazeRemoteImage(link: show.image?.medium).frame(width: 72, height: 102)
                    VStack(alignment: .leading, spacing: 4) {
                        Text(show.name).font(.title3.weight(.semibold)).lineLimit(2)
                        Text([show.year.map(String.init), show.status, show.channelName].compactMap { $0 }.joined(separator: " · "))
                            .font(.caption).foregroundStyle(.secondary)
                        if preferences.tvmazeSeriesDetails {
                            if let rating = show.rating?.average {
                                Label(String(format: "%.1f", rating), systemImage: "star.fill").font(.caption).foregroundStyle(.secondary)
                            }
                            if !show.genres.isEmpty {
                                Text(show.genres.joined(separator: ", ")).font(.caption).foregroundStyle(.secondary).lineLimit(2)
                            }
                        }
                        if let link = show.url { Link("View on TVmaze", destination: link).font(.caption) }
                    }
                    Spacer(minLength: 0)
                }
                if preferences.tvmazeSeriesDetails, let summary = show.plainSummary {
                    ScrollView { Text(summary).font(.callout).frame(maxWidth: .infinity, alignment: .leading) }.frame(maxHeight: 130)
                }
                if preferences.tvmazeSeriesDetails, preferences.tvmazeCast, !cast.wrappedValue.isEmpty {
                    Divider()
                    Text("Cast").font(.headline)
                    LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 8, alignment: .top), count: 4), spacing: 12) {
                        ForEach(cast.wrappedValue.prefix(12)) { member in castMember(member) }
                    }
                }
            } else {
                Text(state.wrappedValue).foregroundStyle(.secondary).frame(maxWidth: .infinity)
            }
        }
    }

    @ViewBuilder private func castMember(_ member: TVmazeCastMember) -> some View {
        let content = VStack(spacing: 4) {
            TVmazeRemoteImage(link: member.person.image?.medium, circular: true).frame(width: 52, height: 52)
            Text(member.person.name).font(.caption.weight(.medium)).lineLimit(2).multilineTextAlignment(.center)
            if let character = member.character?.name, !character.isEmpty {
                Text(character).font(.caption2).foregroundStyle(.secondary).lineLimit(2).multilineTextAlignment(.center)
            }
        }.frame(maxWidth: .infinity)
        if let link = member.personURL { Link(destination: link) { content }.buttonStyle(.plain).help("Open \(member.person.name) on TVmaze") }
        else { content }
    }
}

/// The "wrong show?" sheet.
struct TVmazeShowPicker: View {
    let query: TVmazeQuery
    @ObservedObject var preferences: PlayerPreferences
    @Environment(\.dismiss) private var dismiss
    private let text = State(initialValue: "")
    private let results = State<[TVmazeShow]>(initialValue: [])
    private let message = State<String?>(initialValue: nil)
    private let loading = State(initialValue: false)

    init(query: TVmazeQuery, preferences: PlayerPreferences = .shared) { self.query = query; self.preferences = preferences }

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Choose the show for “\(query.title)”").font(.headline)
            HStack {
                TextField("Search TVmaze", text: text.projectedValue).textFieldStyle(.roundedBorder).onSubmit(search)
                Button("Search", action: search).disabled(loading.wrappedValue)
            }
            if let message = message.wrappedValue {
                Text(message).foregroundStyle(.secondary).frame(maxWidth: .infinity, maxHeight: .infinity)
            } else {
                List(results.wrappedValue) { show in
                    Button { choose(show) } label: {
                        HStack(spacing: 10) {
                            TVmazeRemoteImage(link: show.image?.medium).frame(width: 38, height: 54)
                            VStack(alignment: .leading, spacing: 2) {
                                Text(show.name).font(.body.weight(.medium))
                                Text([show.year.map(String.init), show.channelName, show.status].compactMap { $0 }.joined(separator: " · "))
                                    .font(.caption).foregroundStyle(.secondary)
                                if let summary = show.plainSummary { Text(summary).font(.caption).foregroundStyle(.secondary).lineLimit(2) }
                            }
                            Spacer()
                        }.contentShape(Rectangle())
                    }.buttonStyle(.plain)
                }
            }
            HStack {
                Text("Applies to every folder named “\(query.title)”.").font(.caption).foregroundStyle(.secondary)
                Spacer()
                Button("Cancel") { dismiss() }.keyboardShortcut(.cancelAction)
            }
        }
        .padding(18).frame(width: 480, height: 540)
        .onAppear { text.wrappedValue = query.title; search() }
    }

    private func search() {
        let term = text.wrappedValue
        loading.wrappedValue = true; message.wrappedValue = "Searching…"
        Task {
            do {
                let found = try await TVmazeService.shared.candidates(matching: term)
                results.wrappedValue = found
                message.wrappedValue = found.isEmpty ? "No shows found." : nil
            } catch { message.wrappedValue = "Could not reach TVmaze." }
            loading.wrappedValue = false
        }
    }

    private func choose(_ show: TVmazeShow) {
        Task {
            await TVmazeService.shared.setOverride(show, for: query)
            preferences.tvmazeMatchesChanged()
            dismiss()
        }
    }
}
