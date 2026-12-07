import SwiftUI
import PlayerCore
import PlayerPresentation

@MainActor
final class SubtitleSearchModel: ObservableObject {
    @Published var query: String
    @Published var useHash = true
    @Published var language: String
    @Published private(set) var results: [OnlineSubtitle] = []
    @Published private(set) var busy = false
    @Published private(set) var message = "Choose a language, then search."
    @Published private(set) var page = 0
    @Published private(set) var pages = 0
    @Published var selection: Int?
    private var task: Task<Void, Never>?
    private var generation = UUID()
    private var lastSearch: (query: String, language: String, useHash: Bool)?
    private let settings: OpenSubtitlesSettings
    let media: URL
    let mediaSession: UUID
    init(media: URL, mediaSession: UUID, settings: OpenSubtitlesSettings? = nil) {
        self.media = media; self.mediaSession = mediaSession
        self.settings = settings ?? .shared
        language = self.settings.language
        query = media.deletingPathExtension().lastPathComponent.replacingOccurrences(of: ".", with: " ").replacingOccurrences(of: "_", with: " ")
    }
    func cancel() { task?.cancel(); generation = UUID(); busy = false }
    func search(more: Bool = false) {
        cancel()
        guard settings.configured else { message = "Add an API key in OpenSubtitles settings first."; return }
        guard !settings.needsSignIn else { message = "Sign in again in OpenSubtitles settings to use your account."; return }
        if !more {
            results = []; selection = nil; page = 0; pages = 0
            lastSearch = (query, language, useHash)
        }
        guard let search = lastSearch else { return }
        let nextPage = page + 1
        let id = generation
        let client = settings.client()
        let media = media
        let lookup = PlayerPreferences.shared.tvmazeSubtitleSearch
        let options = PlayerPreferences.shared.tvmazeOptions
        busy = true; message = "Searching OpenSubtitles…"
        task = Task {
            do {
                // TVmaze only sharpens the search; without it the search still runs.
                let hints = lookup ? try? await TVmazeService.shared.subtitleHints(for: media, options: options) : nil
                try Task.checkCancellation()
                let response = try await client.search(media: media, query: search.query, language: search.language, useHash: search.useHash,
                                                       page: nextPage, hints: hints)
                guard !Task.isCancelled, generation == id else { return }
                let existing = Set(results.map(\.id))
                results += response.items.filter { !existing.contains($0.id) }
                page = nextPage; pages = response.pages
                message = results.isEmpty ? "No subtitles found. Try editing the title or turning off file matching." : "\(results.count) results. Choose a release that matches your video."
            } catch {
                guard !Task.isCancelled, generation == id else { return }
                message = error.localizedDescription
            }
            busy = false
        }
    }
    func download(player: PlayerModel) {
        guard !busy, let selected = results.first(where: { $0.id == selection }) else { return }
        guard !settings.needsSignIn else { message = "Sign in again in OpenSubtitles settings to use your account."; return }
        cancel()
        let id = generation
        let client = settings.client()
        let saveBesideMedia = settings.saveBesideMedia
        busy = true; message = "Downloading subtitles…"
        task = Task {
            do {
                let result = try await client.download(selected)
                guard !Task.isCancelled, generation == id else { return }
                guard player.mediaSession == mediaSession, player.media == media, player.loaded else {
                    busy = false; message = "The video changed or is no longer loaded. Reopen subtitle search for the current video."; return
                }
                let subtitleURL: URL
                do {
                    subtitleURL = try saveBesideMedia ? result.saveBesideMedia(media, subtitle: selected) : result.url
                } catch {
                    busy = false
                    message = "Downloaded, but couldn’t save beside the media: \(error.localizedDescription) Turn off Save beside media and retry to use the saved local copy without another download."
                    return
                }
                guard player.addSubtitle(subtitleURL) else {
                    busy = false; message = player.notice ?? "Could not load these subtitles."; return
                }
                if let remaining = result.remaining {
                    player.notice = "OpenSubtitles: \(remaining) downloads remaining." + (result.resetTime.map { " Allowance resets in \($0)." } ?? "")
                }
                player.showOnlineSubtitles = false
            } catch {
                guard !Task.isCancelled, generation == id else { return }
                message = error.localizedDescription
            }
            busy = false
        }
    }
}

struct SubtitleSearchView: View {
    @Bindable var player: PlayerModel
    @StateObject private var search: SubtitleSearchModel
    @ObservedObject var settings = OpenSubtitlesSettings.shared
    init(player: PlayerModel, media: URL) {
        self.player = player
        _search = StateObject(wrappedValue: SubtitleSearchModel(media: media, mediaSession: player.mediaSession))
    }
    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack {
                Text("Find subtitles online").font(.headline)
                Spacer()
                Button(settings.needsSignIn ? "Sign in again…" : "OpenSubtitles settings…") { player.onOpenOpenSubtitlesSettings?() }.disabled(search.busy)
            }
            Text(search.media.lastPathComponent).font(.callout).foregroundStyle(.secondary).lineLimit(1)
            HStack {
                TextField("Movie or episode title", text: $search.query).onSubmit { search.search() }
                Button("Search") { search.search() }.disabled(search.busy || !settings.configured || settings.needsSignIn)
            }.textFieldStyle(.roundedBorder)
            HStack {
                OpenSubtitlesLanguagePicker(language: $search.language).frame(width: 250)
                Spacer()
                Toggle("Prefer file matches", isOn: $search.useHash)
            }.disabled(search.busy)
            List(selection: $search.selection) {
                ForEach(search.results) { subtitle in
                    VStack(alignment: .leading, spacing: 4) {
                        Text(subtitle.release).font(.body).lineLimit(2)
                        Text(subtitle.name).font(.callout).foregroundStyle(.secondary).lineLimit(1)
                        HStack(spacing: 10) {
                            Text(subtitle.language.uppercased())
                            if subtitle.hashMatch { Label("File match", systemImage: "checkmark.circle") }
                            if subtitle.hearingImpaired { Text("Hearing impaired") }
                            Text("\(subtitle.downloads) downloads")
                        }.font(.callout).foregroundStyle(.secondary)
                    }.padding(.vertical, 4).tag(subtitle.id)
                }
            }.overlay {
                if search.results.isEmpty && !search.busy { Text("Search OpenSubtitles to see available releases.").foregroundStyle(.secondary) }
            }
            HStack {
                if search.busy { ProgressView().controlSize(.small) }
                Text(settings.configured ? search.message : "Add your API key in OpenSubtitles settings to start searching.")
                    .font(.body).textSelection(.enabled)
            }
            Toggle("Save beside media", isOn: $settings.saveBesideMedia)
                .help("Save a copy in the media file’s folder. Existing subtitles are kept. This choice is remembered.")
                .disabled(search.busy)
            HStack {
                if search.page > 0 && search.page < search.pages {
                    Button("More results") { search.search(more: true) }.disabled(search.busy)
                }
                Spacer()
                Button("Close") { search.cancel(); player.showOnlineSubtitles = false }.keyboardShortcut(.cancelAction)
                Button("Download & Use") { search.download(player: player) }.disabled(search.selection == nil || search.busy || settings.needsSignIn)
            }
        }.padding(22).frame(width: 680, height: 510)
        .onDisappear { search.cancel() }
        .onChange(of: settings.language) { _, language in search.language = language }
        .onChange(of: player.mediaSession) { _, _ in search.cancel(); player.showOnlineSubtitles = false }
    }
}
