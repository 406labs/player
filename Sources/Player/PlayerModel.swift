import AppKit
import Combine
import PlayerCore
import UniformTypeIdentifiers
import PlayerEngine

struct MediaChapter: Identifiable {
    let id: Int
    let title: String
    let time: Double
}

struct PlaybackIndicator {
    let symbol: String
    let text: String
    var progress: Double? = nil
    var chapterName: String? = nil
}

struct NextFilePrompt: Identifiable {
    let id = UUID()
    let current: URL
    let next: URL
}

/// A series' authoritative episode list, held while one of its folders is open.
struct TVmazeEpisodeOrder {
    let folder: URL
    let title: String
    let catalog: EpisodeCatalog
}

final class PlayerModel: ObservableObject {
    let engine: MPVEngine
    private let store = RecordStore()
    private let historyStore: PlaybackHistoryStore?
    let finder = FinderTracking()
    private var record = PlaybackRecord()
    @Published private(set) var loaded = false { didSet { updateSamplingTimer() } }
    private var handledEOF = false
    @Published var nextFilePrompt: NextFilePrompt?
    private var lastUnmutedVolume: Double = 80
    private var preferencesSubscription: AnyCancellable?
    private var renderingQualitySubscription: AnyCancellable?
    private var powerSourceFeedbackSubscription: AnyCancellable?
    private let powerSource: PowerSourceMonitor
    private var finderPreferencesSubscription: AnyCancellable?
    @Published private(set) var chapters: [MediaChapter] = []
    @Published private(set) var bookmarkList = BookmarkList()
    var bookmarks: [Double] { bookmarkList.times }
    /// The last removal, kept for this media session so it can be put back.
    @Published private(set) var removedBookmarks: [Bookmark] = []
    /// The bookmark navigation last landed on; cleared by any other seek.
    private var visitedBookmark: Double?
    private var pendingStart: Double?
    private let introStore = IntroStore(directory: PlayerPreferences.episodeCacheDirectory)
    private var automaticallySkipped: Set<EpisodeSegmentKind> = []
    private lazy var segmentAnalyses: [EpisodeSegmentKind: IntroAnalysis] = [
        .intro: IntroAnalysis(store: introStore, deliver: { DispatchQueue.main.async(execute: $0) }),
        .outro: IntroAnalysis(store: introStore, deliver: { DispatchQueue.main.async(execute: $0) })
    ]
    private struct SegmentState {
        var interval: IntroInterval?
        var dismissed = false
        var analyzing = false
    }
    @Published private var episodeSegments: [EpisodeSegmentKind: SegmentState] = [:]
    /// Smoke tests only: fixed segments stand in for audio detection.
    var smokeTestSegments: [EpisodeSegmentKind: IntroInterval]?
    var introDismissed: Bool { episodeSegments[.intro]?.dismissed == true }
    var outroDismissed: Bool { episodeSegments[.outro]?.dismissed == true }
    var analyzingIntro: Bool { episodeSegments[.intro]?.analyzing == true }
    var playbackIntro: IntroInterval? { playbackSegment(.intro) }
    var playbackOutro: IntroInterval? { playbackSegment(.outro) }
    private func playbackSegment(_ kind: EpisodeSegmentKind) -> IntroInterval? {
        guard let state = episodeSegments[kind], let interval = state.interval else { return nil }
        // Segments come from audio fingerprints, so they follow the track's delay.
        let adjusted = IntroInterval(start: max(0, interval.start + audioDelay), end: min(duration, interval.end + audioDelay))
        return adjusted.isValid(duration: duration) ? adjusted : nil
    }
    private func canSkipSegment(_ kind: EpisodeSegmentKind) -> Bool {
        guard loaded, !isSeeking, let interval = playbackSegment(kind), interval.contains(position) else { return false }
        // Paused exact seeks can settle just before the requested timestamp.
        // Do not offer another skip for the final fraction of a second.
        return interval.end - position > 0.1
    }
    var canSkipIntro: Bool { canSkipSegment(.intro) }
    var canSkipOutro: Bool { canSkipSegment(.outro) }
    var skippableSegment: EpisodeSegmentKind? { canSkipIntro ? .intro : canSkipOutro ? .outro : nil }
    private var pendingMedia: URL?
    private var seekTracker = SeekTracker()
    private var scrubTimer: Timer?
    private var scrubTarget: Double?
    private var lastScrubSeekTime: TimeInterval = -.infinity
    private var scrubForward = true
    private var resumeAfterScrub: Bool?
    private var timer: Timer?
    private var shuttingDown = false
    private var frameStepOrigin: Double?
    private var frameStepDeadline: TimeInterval?
    var isSamplingPlayback: Bool { timer != nil }
    private(set) var sampleCount = 0
    private(set) var saveCount = 0
    let playbackProgress = PlaybackProgress()
    let playbackDiscontinuity = PassthroughSubject<Void, Never>()
    private var indicatorTimer: Timer?
    private var lastSave = Date()
    private var transcriptGeneration = UUID()
    private var extraction: Process?
    private var styledTranscript: String?
    private var renderedSubtitle: (id: Int, file: URL)?
    private var firstAnchor: (subtitle: Double, video: Double)?
    private let metadataEnabled: Bool

    @Published var media: URL?
    @Published private(set) var history: [PlaybackHistoryEntry] = []
    @Published private(set) var folderQueue: FolderQueue?
    @Published private(set) var episodeOrder: TVmazeEpisodeOrder?
    let episodePanelVisibility = HUDVisibility()
    @Published var showEpisodes = false {
        didSet {
            episodePanelVisibility.setVisible(showEpisodes, animated: media != nil)
            if showEpisodes { showSubtitles = false; refreshEpisodes() }
        }
    }
    @Published private(set) var episodeRecords: [URL: PlaybackRecord] = [:]
    @Published private(set) var episodesLoading = false
    @Published private(set) var episodesError: String?
    private var episodeLoadID = UUID()

    func refreshEpisodes() {
        guard let media else { return }
        let id = UUID(); episodeLoadID = id
        do { folderQueue = try FolderQueue(current: media) }
        catch { episodesLoading = false; episodesError = "Could not read this folder: \(error.localizedDescription)"; return }
        episodesError = nil; episodesLoading = true
        let files = folderQueue?.files ?? []
        DispatchQueue.global(qos: .utility).async { [weak self] in
            let store = RecordStore()
            let records = Dictionary(uniqueKeysWithValues: files.map { ($0, store.load(for: $0)) })
            DispatchQueue.main.async { [weak self] in
                guard let self, self.episodeLoadID == id else { return }
                self.episodeRecords = records
                if let current = self.media { self.episodeRecords[current] = self.record }
                self.episodesLoading = false
            }
        }
    }
    func openEpisode(_ url: URL) {
        guard url != media, folderQueue?.files.contains(url) == true else { return }
        open(url)
    }
    func episodes(matching query: String) -> [URL] {
        let search = WordSearch(query)
        return (folderQueue?.files ?? []).filter { search.isEmpty || search.matches($0.deletingPathExtension().lastPathComponent) }
    }
    var position: Double {
        get { playbackProgress.position }
        set {
            guard playbackProgress.position != newValue else { return }
            playbackProgress.position = newValue
            updateActiveCue()
        }
    }
    @Published var duration: Double = 0
    @Published var paused = true { didSet { updateSamplingTimer() } }
    @Published var volume: Double = 80 {
        didSet {
            engine.set("volume", "\(volume)")
            if volume > 0 { lastUnmutedVolume = volume }
            let preferences = PlayerPreferences.shared
            preferences.storedVolume = volume
            preferences.unmutedVolume = lastUnmutedVolume
            if loaded {
                showIndicator(symbol: volume == 0 ? "speaker.slash.fill" : "speaker.wave.2.fill",
                              text: volume == 0 ? "Muted" : "Volume \(Int(volume.rounded()))%", progress: volume / 100)
            }
        }
    }
    @Published var tracks: [MediaTrack] = []
    @Published var selectedSubtitleID = 0
    @Published var selectedAudioID = 0
    @Published private(set) var audioDelay: Double = 0
    @Published var cues: [SubtitleCue] = [] { didSet { rebuildTranscript(); cueIndexDirty = true; updateActiveCue() } }
    @Published private(set) var filteredCues: [SubtitleCue] = []
    @Published private(set) var transcriptRows: [SubtitleTranscriptRow] = []
    @Published private(set) var activeCueIDs: Set<Int> = []
    @Published private(set) var currentCueID: Int?
    private var cueText: [Int: String] = [:]
    private var cueIndex = TranscriptCueIndex()
    private var cueIndexDirty = true
    private(set) var transcriptFocusUpdateCount = 0
    @Published var selectedCueID: Int?
    @Published var sync = SubtitleSync() { didSet { rebuildTranscriptRows(); cueIndexDirty = true; updateActiveCue() } }
    let subtitlePanelVisibility = HUDVisibility()
    @Published var showSubtitles = false {
        didSet {
            subtitlePanelVisibility.setVisible(showSubtitles, animated: media != nil)
            if showSubtitles { updateActiveCue(); showEpisodes = false }
        }
    }
    let visualSubtitlePanelVisibility = HUDVisibility()
    @Published var showVisualSubtitleSync = false {
        didSet { visualSubtitlePanelVisibility.setVisible(showVisualSubtitleSync, animated: media != nil) }
    }
    @Published private var visualSyncUndo: (before: SubtitleSync, after: SubtitleSync, session: UUID, track: Int)?
    var canUndoVisualSubtitleSync: Bool {
        guard let undo = visualSyncUndo else { return false }
        return undo.session == mediaSession && undo.track == selectedSubtitleID && undo.after == sync
    }
    @Published var showOnlineSubtitles = false
    var onOpenOpenSubtitlesSettings: (() -> Void)?
    @Published private(set) var mediaSession = UUID()
    @Published var showJumpToTime = false
    @Published var showBookmarkTime = false { didSet { if !showBookmarkTime { editingBookmark = nil } } }
    /// Set while the bookmark sheet is renaming or moving an existing bookmark.
    private(set) var editingBookmark: Bookmark?
    let clipPanelVisibility = HUDVisibility()
    @Published var showClipExport = false {
        didSet {
            clipPanelVisibility.setVisible(showClipExport, animated: media != nil)
            if oldValue && !showClipExport {
                stopClipPreview()
                if clipExporter.source?.media == media, let selection = clipExporter.selection {
                    clipStart = selection.start; clipEnd = selection.end
                }
            }
        }
    }
    @Published private(set) var isPreviewingClip = false
    private var clipPreviewTimer: Timer?
    var clipFrameStep: Double {
        let fps = engine.number("estimated-vf-fps") ?? 30
        return fps.isFinite && fps >= 1 && fps <= 240 ? 1 / fps : 1 / 30
    }
    func stopClipPreview() {
        clipPreviewTimer?.invalidate(); clipPreviewTimer = nil
        if isPreviewingClip { engine.set("pause", "yes"); paused = true }
        isPreviewingClip = false
    }
    func previewClip() {
        if isPreviewingClip { stopClipPreview(); return }
        guard showClipExport, clipExporter.source?.media == media, let selection = clipExporter.selection else { return }
        seek(selection.start, showFeedback: false)
        isPreviewingClip = true; engine.set("pause", "no"); paused = false
        let session = mediaSession, began = Date()
        var armed = false
        let timer = Timer(timeInterval: 0.03, repeats: true) { [weak self] _ in
            guard let self else { return }
            guard self.mediaSession == session, self.showClipExport else { self.stopClipPreview(); return }
            guard !self.engine.flag("seeking"), let position = self.engine.number("time-pos") else { return }
            if !armed {
                armed = position >= selection.start - 0.1 && position <= selection.start + 0.75
                if !armed { if Date().timeIntervalSince(began) > 3 { self.stopClipPreview() }; return }
            }
            if position >= selection.end - self.clipFrameStep / 2 || self.engine.flag("eof-reached") {
                self.stopClipPreview()
                self.seek(max(selection.start, selection.end - self.clipFrameStep), showFeedback: false)
            }
        }
        clipPreviewTimer = timer; RunLoop.main.add(timer, forMode: .common)
    }
    func adjustClipEdge(_ edge: ClipSelection.Edge, to time: Double) {
        guard !clipExporter.running, clipExporter.outputs.isEmpty,
              clipExporter.source?.media == media, var selection = clipExporter.selection else { return }
        stopClipPreview(); engine.set("pause", "yes"); paused = true
        selection.set(edge, to: time, step: clipFrameStep); clipExporter.setSelection(selection)
        seek(edge == .start ? selection.start : max(selection.start, selection.end - clipFrameStep), showFeedback: false)
    }
    @Published private(set) var clipStart: Double?
    @Published private(set) var clipEnd: Double?
    let clipExporter = ClipExportController()
    var canExportClip: Bool { loaded && duration.isFinite && duration > 0 && (clipSource?.modes.isEmpty == false) }
    private var clipSource: ClipExportSource? {
        guard let media else { return nil }
        let video = selectedEmbeddedVideo
        let audio = audioTracks.first { $0.id == selectedAudioID }
        return ClipExportSource(media: media, duration: duration, videoStream: video?.streamIndex,
                                audioStream: audio?.streamIndex ?? (audio?.externalFile != nil ? 0 : nil),
                                audioFile: audio?.externalFile.map { URL(fileURLWithPath: $0) })
    }
    func markClipStart() {
        guard canExportClip, position < duration else { return }
        if showClipExport { adjustClipEdge(.start, to: position); return }
        clipStart = max(0, position)
        if let end = clipEnd, end <= position { clipEnd = nil }
        showIndicator(symbol: "scissors", text: "Clip start · \(clockTime(position))")
    }
    func markClipEnd() {
        if showClipExport { adjustClipEdge(.end, to: position); return }
        guard canExportClip, position > (clipStart ?? 0) else {
            showIndicator(symbol: "scissors", text: "Choose an end after the clip start"); return
        }
        clipEnd = min(position, duration)
        if clipStart == nil { clipStart = 0 }
        showIndicator(symbol: "scissors", text: "Clip end · \(clockTime(position))")
    }
    func openClipExport() {
        if showClipExport { showClipExport = false; return }
        if clipExporter.running { showClipExport = true; return }
        guard canExportClip, let source = clipSource else { return }
        if isPictureInPicture { onTogglePictureInPicture?() }
        clipExporter.prepare(source: source, audioTitle: audioTracks.first { $0.id == selectedAudioID }?.title,
                             start: clipStart, end: clipEnd, position: position, subtitleTracks: subtitleTracks,
                             selectedSubtitleID: selectedSubtitleID, subtitleTiming: record.syncByTrack)
        engine.set("pause", "yes"); paused = true
        showClipExport = true
    }
    @Published var showShortcuts = false
    @Published var isPictureInPicture = false { didSet { updateSubtitlePosition() } }
    var onTogglePictureInPicture: (() -> Void)?
    var selectedEmbeddedVideo: MediaTrack? { tracks.first { $0.kind == "video" && $0.selected && $0.externalFile == nil } }
    var timelineVideoStream: Int? {
        guard let video = selectedEmbeddedVideo, !video.isAlbumArt else { return nil }
        return video.streamIndex
    }
    var canPictureInPicture: Bool { media != nil && tracks.contains(where: { $0.kind == "video" }) }
    @Published var search = "" { didSet { filterTranscript() } }
    @Published var notice: String?
    @Published var transcriptStatus = "Choose a subtitle track or open a subtitle file."
    @Published var hasFirstAnchor = false
    @Published var isSeeking = false { didSet { updateSamplingTimer() } }
    @Published var dropTargeted = false
    @Published var isFullscreen = false {
        didSet {
            if !isFullscreen { fullscreenHUD.setVisible(false, animated: false) }
            updateSubtitlePosition()
        }
    }
    let fullscreenHUD = HUDVisibility()
    @Published var fullscreenControlsVisible = false {
        didSet { fullscreenHUD.setVisible(fullscreenControlsVisible, animated: isFullscreen) }
    }
    var fullscreenVideoHeight: CGFloat = 0 { didSet { updateSubtitlePosition() } }
    var fullscreenHUDHeight: CGFloat = 0 { didSet { updateSubtitlePosition() } }
    private var pictureInPictureVideoHeight: CGFloat = 0
    private var pictureInPictureHUDHeight: CGFloat = 0
    private var appliedSubtitlePosition: Double?
    private var appliedASSOverride: String?
    var fullscreenControlsHovered = false
    var fullscreenPopoverOpen = false
    @Published private(set) var indicator: PlaybackIndicator?

    private func showIndicator(symbol: String, text: String, progress: Double? = nil, chapterName: String? = nil) {
        indicatorTimer?.invalidate()
        indicator = PlaybackIndicator(symbol: symbol, text: text, progress: progress, chapterName: chapterName)
        let timer = Timer(timeInterval: 1.5, repeats: false) { [weak self] _ in self?.indicator = nil }
        indicatorTimer = timer
        RunLoop.main.add(timer, forMode: .common)
    }

    var subtitleTracks: [MediaTrack] { tracks.filter { $0.kind == "sub" } }
    var audioTracks: [MediaTrack] { tracks.filter { $0.kind == "audio" } }
    var selectedTrack: MediaTrack? { subtitleTracks.first { $0.id == selectedSubtitleID } }
    var selectedCue: SubtitleCue? { cues.first { $0.id == selectedCueID } }
    private func rebuildTranscript() {
        cueText = Dictionary(cues.map { ($0.id, $0.plainText) }, uniquingKeysWith: { first, _ in first })
        filterTranscript()
    }

    private func filterTranscript() {
        filteredCues = Subtitles.search(cues, query: search)
        rebuildTranscriptRows()
    }

    private func rebuildTranscriptRows() {
        transcriptRows = filteredCues.map {
            SubtitleTranscriptRow(id: $0.id, time: sync.videoTime(for: $0.start), text: cueText[$0.id] ?? $0.text)
        }
    }

    private func updateActiveCue() {
        // Only the transcript consumes these values. Refresh synchronously on
        // reopening, using the latest position, cues and synchronization edits.
        guard showSubtitles else { return }
        if cueIndexDirty {
            cueIndex = TranscriptCueIndex(cues: cues, sync: sync)
            cueIndexDirty = false
        }
        transcriptFocusUpdateCount += 1
        let focus = cueIndex.focus(at: position)
        if activeCueIDs != focus.ids { activeCueIDs = focus.ids }
        if currentCueID != focus.currentID { currentCueID = focus.currentID }
    }

    init(metadataEnabled: Bool = true, historyFile: URL? = nil,
         powerSource: PowerSourceMonitor = PowerSourceMonitor()) throws {
        self.powerSource = powerSource
        self.metadataEnabled = metadataEnabled
        // Automated playback fixtures must not appear in the user's recent files.
        historyStore = metadataEnabled || historyFile != nil ? PlaybackHistoryStore(file: historyFile) : nil
        engine = try MPVEngine()
        fullscreenHUD.onChange = { [weak self] _ in self?.updateSubtitlePosition() }
        changeHistory { try $0.load() }
        let preferences = PlayerPreferences.shared
        renderingQualitySubscription = preferences.$videoRenderingQuality.combineLatest(powerSource.$isOnACPower)
            .map { quality, connected in quality.resolved(isOnACPower: connected) }
            .removeDuplicates()
            .sink { [weak self] quality in self?.engine.applyRenderingQuality(quality) }
        powerSourceFeedbackSubscription = powerSource.$isOnACPower.dropFirst()
            .sink { [weak self] connected in
                guard let self, self.loaded, preferences.videoRenderingQuality == .automatic else { return }
                let quality: VideoRenderingQuality = connected ? .highQuality : .efficient
                self.showIndicator(symbol: connected ? "powerplug.fill" : "leaf.fill", text: quality.title)
            }
        if preferences.rememberVolume {
            let savedVolume = preferences.storedVolume
            lastUnmutedVolume = preferences.unmutedVolume; volume = savedVolume
        }
        engine.set("volume", "\(volume)")
        applySubtitleAppearance()
        preferencesSubscription = preferences.objectWillChange.debounce(for: .milliseconds(50), scheduler: RunLoop.main).sink { [weak self] in
            self?.applySubtitleAppearance()
        }
        engine.onRendererReady = { [weak self] in self?.loadPendingMedia() }
        engine.onFileLoaded = { [weak self] in self?.fileLoaded() }
        engine.onTracksChanged = { [weak self] in self?.refreshTracks() }
        engine.onPlaybackStateChanged = { [weak self] in self?.sample() }
        engine.onEnd = { [weak self] ended, error in
            guard let self, self.media != nil else { return }
            if ended && !self.isSeeking && self.seekTracker.target == nil { self.finishPlayback() }
            if let error { self.loaded = false; self.notice = "Could not play this file: \(error)" }
        }
        finder.onError = { [weak self] in self?.notice = $0 }
        finder.onErrorResolved = { [weak self] message in
            if self?.notice == message { self?.notice = nil }
        }
        finderPreferencesSubscription = preferences.$finderTags.combineLatest(preferences.$finderComments, preferences.$finderTagColor)
            .sink { [weak self] tags, comments, color in
                guard let self else { return }
                let enabled = self.finder.configure(tags: self.metadataEnabled && tags, comments: self.metadataEnabled && comments, color: color)
                guard self.loaded, let media = self.media else { return }
                if enabled.tags { self.finder.markOpened(media) }
                if enabled.comments { self.finder.saveProgress(media: media, position: self.position, duration: self.duration) }
            }
        updateSamplingTimer()
    }

    func openPanel(subtitles: Bool = false) {
        let panel = NSOpenPanel()
        panel.title = subtitles ? "Open subtitles" : "Open media"
        panel.canChooseDirectories = false; panel.allowsMultipleSelection = false
        panel.allowedContentTypes = (subtitles ? Self.subtitleExtensions : Self.mediaExtensions).compactMap { UTType(filenameExtension: $0) }
        panel.begin { [weak self] response in
            if response == .OK, let url = panel.url { self?.open(url) }
        }
    }

    static let subtitleExtensions = ["srt", "vtt", "ass", "ssa", "sub"]
    static let mediaExtensions = FolderQueue.mediaExtensions

    private func changeHistory(_ change: (PlaybackHistoryStore) throws -> Void) {
        guard let historyStore else { return }
        do { try change(historyStore) }
        catch { notice = "Playback history could not be saved or loaded: \(error.localizedDescription)" }
        history = historyStore.entries
    }

    func openHistory(_ entry: PlaybackHistoryEntry) {
        guard entry.isAvailable else { notice = "This file is unavailable. Reconnect its drive or open it from its new location."; return }
        open(entry.url)
    }

    /// The file before or after the current one: by TVmaze's episode order when
    /// that is turned on and known, otherwise by name.
    func adjacentFile(_ direction: Int, in queue: FolderQueue? = nil) -> URL? {
        guard let queue = queue ?? folderQueue else { return nil }
        return Self.adjacentFile(direction, in: queue, order: episodeOrder)
    }

    private static func adjacentFile(_ direction: Int, in queue: FolderQueue, order: TVmazeEpisodeOrder?) -> URL? {
        let current = queue.files[queue.currentIndex]
        if PlayerPreferences.shared.tvmazeEpisodeOrder, let order, order.folder == current.deletingLastPathComponent().standardizedFileURL {
            switch order.catalog.navigate(from: current, in: queue.files, direction: direction, showTitle: order.title) {
            case .file(let url): return url
            case .none: return nil
            case .unavailable: break
            }
        }
        return queue.adjacent(direction)
    }

    @MainActor private static func episodeOrder(for url: URL) async -> TVmazeEpisodeOrder? {
        guard let query = TVmazeQuery(media: url),
              let found = try? await TVmazeService.shared.catalog(for: query, options: PlayerPreferences.shared.tvmazeOptions),
              !found.catalog.isEmpty else { return nil }
        return TVmazeEpisodeOrder(folder: url.deletingLastPathComponent().standardizedFileURL, title: query.title, catalog: found.catalog)
    }

    /// Fetch the episode list in the background so Next never waits on the network.
    private func prepareEpisodeOrder(for url: URL) {
        guard PlayerPreferences.shared.tvmazeEpisodeOrder else { return }
        let folder = url.deletingLastPathComponent().standardizedFileURL
        guard episodeOrder?.folder != folder else { return }
        episodeOrder = nil
        // The service runs on its own actor; publish its result on the UI actor.
        Task { @MainActor [weak self] in
            guard let order = await Self.episodeOrder(for: url) else { return }
            guard let self, self.media?.deletingLastPathComponent().standardizedFileURL == folder else { return }
            self.episodeOrder = order
        }
    }

    func continueWatching(_ folder: PlaybackHistoryFolder) {
        let entry = folder.lastPlayed
        guard entry.isFinished else { openHistory(entry); return }
        guard PlayerPreferences.shared.tvmazeEpisodeOrder else { openNext(after: entry, in: folder.id, order: nil); return }
        // Opening the file also updates AppKit and must resume on the main actor.
        Task { @MainActor [weak self] in
            let order = await Self.episodeOrder(for: entry.url)
            self?.openNext(after: entry, in: folder.id, order: order)
        }
    }

    private func openNext(after entry: PlaybackHistoryEntry, in folder: URL, order: TVmazeEpisodeOrder?) {
        do {
            let queue = try FolderQueue(current: entry.url)
            guard let next = Self.adjacentFile(1, in: queue, order: order) else {
                notice = "There is no next media file in \(folder.lastPathComponent)."
                return
            }
            open(next)
        } catch { notice = "Could not read this folder: \(error.localizedDescription)" }
    }

    func removeHistory(_ entry: PlaybackHistoryEntry) { changeHistory { try $0.remove(entry.id) } }
    func removeHistoryFolder(_ folder: URL) { changeHistory { try $0.removeFolder(folder) } }
    var openFolderInFinder: (URL) -> Bool = { NSWorkspace.shared.selectFile(nil, inFileViewerRootedAtPath: $0.path) }
    func clearHistory() { changeHistory { try $0.clear() } }

    func showHistory() {
        sample(); save()
        resetIntro()
        bookmarkList = BookmarkList(); removedBookmarks = []; visitedBookmark = nil; pendingStart = nil
        showBookmarkTime = false
        showClipExport = false; clipStart = nil; clipEnd = nil
        removeRenderedSubtitle()
        mediaSession = UUID(); showOnlineSubtitles = false
        nextFilePrompt = nil
        loaded = false; pendingMedia = nil; media = nil
        cancelScrubPreview()
        seekTracker = SeekTracker()
        resumeAfterScrub = nil
        engine.command(["stop"])
        transcriptGeneration = UUID(); cancelExtraction()
        indicatorTimer?.invalidate(); indicator = nil
        position = 0; duration = 0; paused = true; isSeeking = false
        tracks = []; cues = []; selectedCueID = nil; selectedAudioID = 0; selectedSubtitleID = 0
        chapters = []; folderQueue = nil; showSubtitles = false; showVisualSubtitleSync = false
        showEpisodes = false; episodeLoadID = UUID(); episodeRecords = [:]; episodesLoading = false
        sync = SubtitleSync(); audioDelay = 0; resetAnchor()
        // History belongs to the player, even when a sheet or Settings has focus.
        if let window = NSApp.windows.first(where: { $0 is PlayerWindow }) {
            window.title = "Player"
        }
        changeHistory { try $0.load() }
    }

    func navigateFolder(_ direction: Int) {
        guard let media, direction == -1 || direction == 1 else { return }
        do {
            // Refresh to account for files added or removed since opening the folder.
            let queue = try FolderQueue(current: media)
            folderQueue = queue
            prepareEpisodeOrder(for: media)
            guard let next = adjacentFile(direction, in: queue) else {
                showIndicator(symbol: direction > 0 ? "forward.end" : "backward.end",
                              text: direction > 0 ? "Last file in this folder" : "First file in this folder")
                return
            }
            open(next)
            if self.media == next {
                let position = folderQueue.map { "\($0.currentIndex + 1)/\($0.files.count) · " } ?? ""
                showIndicator(symbol: direction > 0 ? "forward.end.fill" : "backward.end.fill",
                              text: position + next.lastPathComponent)
            }
        } catch {
            notice = "Could not read this folder: \(error.localizedDescription)"
            showIndicator(symbol: "folder.badge.questionmark", text: "Could not read this folder")
        }
    }

    /// `start` opens at that time instead of the saved resume position.
    func open(_ url: URL, at start: Double? = nil) {
        guard url.isFileURL else { notice = "Player opens local files."; return }
        let url = url.standardizedFileURL
        if Self.subtitleExtensions.contains(url.pathExtension.lowercased()) { addSubtitle(url); return }
        guard Self.mediaExtensions.contains(url.pathExtension.lowercased()) else {
            notice = "Choose a local video or audio file."; return
        }
        guard FileManager.default.isReadableFile(atPath: url.path) else { notice = "This file is not readable."; return }
        sample(); save()
        resetIntro()
        showBookmarkTime = false
        showClipExport = false; clipStart = nil; clipEnd = nil
        removeRenderedSubtitle()
        mediaSession = UUID(); showOnlineSubtitles = false
        nextFilePrompt = nil
        indicatorTimer?.invalidate(); indicator = nil
        loaded = false; handledEOF = false; chapters = []; media = url; record = store.load(for: url)
        bookmarkList = BookmarkList(record.bookmarks); removedBookmarks = []; visitedBookmark = nil
        pendingStart = start.flatMap { $0.isFinite && $0 >= 0 ? $0 : nil }
        cancelScrubPreview()
        seekTracker = SeekTracker()
        resumeAfterScrub = nil
        position = 0; duration = 0; paused = false; isSeeking = false; cues = []; tracks = []; selectedSubtitleID = 0
        selectedAudioID = 0; audioDelay = 0
        folderQueue = try? FolderQueue(current: url)
        prepareEpisodeOrder(for: url)
        episodeLoadID = UUID(); episodesLoading = false
        if showEpisodes { refreshEpisodes() }
        sync = SubtitleSync(); resetAnchor(); selectedCueID = nil; search = ""; notice = nil
        transcriptGeneration = UUID(); cancelExtraction()
        engine.set("sub-delay", "0"); engine.set("sub-speed", "1"); engine.set("sid", "auto")
        engine.set("audio-delay", "0"); engine.set("aid", "auto")
        pendingMedia = url
        loadPendingMedia()
        NSApp.windows.first?.title = url.deletingPathExtension().lastPathComponent
    }

    private func loadPendingMedia() {
        guard engine.rendererReady, let pendingMedia else { return }
        self.pendingMedia = nil
        if engine.command(["loadfile", pendingMedia.path]) < 0 { notice = "Could not open this media file." }
    }

    private func fileLoaded() {
        guard let media else { return }
        // A prior load may finish after another file was requested.
        guard engine.path == media.path else { return }
        loaded = true
        chapters = engine.list("chapter-list").enumerated().compactMap { index, raw in
            guard let time = raw["time"] as? Double, time.isFinite else { return nil }
            let title = (raw["title"] as? String ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            let unnamed = title.isEmpty || title.lowercased() == "(unnamed)"
            return MediaChapter(id: index, title: unnamed ? "Chapter \(index + 1)" : title, time: time)
        }
        applySubtitleAppearance()
        duration = engine.playbackState.duration ?? 0
        if let start = pendingStart { seek(start, showFeedback: false) }
        else if record.resumePosition > 0 { seek(record.resumePosition, showFeedback: false) }
        pendingStart = nil
        for path in record.externalSubtitles where FileManager.default.isReadableFile(atPath: path) {
            engine.command(["sub-add", path, "auto"])
        }
        tracks = engine.tracks().map(MediaTrack.init)
        let preferences = PlayerPreferences.shared
        let choices = preferences.rememberTrackChoices ? preferences.trackPreferences : TrackPreferences()
        let subtitleID = choices.subtitleID(in: subtitleTracks, savedKey: record.subtitleKey)
            ?? subtitleTracks.first(where: \.selected)?.id ?? 0
        let audioID = choices.audioID(in: audioTracks, savedKey: record.audioKey)
            ?? audioTracks.first(where: \.selected)?.id ?? 0
        chooseSubtitle(subtitleID, showFeedback: false, rememberChoice: false)
        if audioID != 0 {
            chooseAudio(audioID, showFeedback: false, rememberChoice: false)
        } else {
            activateAudio(0)
        }
        if metadataEnabled { finder.markOpened(media) }
        let chapterTitle = chapters.last { $0.time <= record.position }?.title
        changeHistory { try $0.recordOpened(media, position: record.position, duration: duration > 0 ? duration : record.duration, chapterTitle: chapterTitle) }
        // Bookmarks travel with the file, so its history entry may not know about them yet.
        changeHistory { try $0.updateBookmarkCount(for: media, count: bookmarkList.items.count) }
        // Resume only once this file is loaded. Unpausing the previous file
        // at EOF lets mpv's keep-open logic pause again during the handoff.
        engine.set("pause", "no")
        paused = false
        lastSave = Date()
    }

    func refreshTracks() {
        guard loaded else { return }
        let rawTracks = engine.tracks()
        let renderedSelected = rawTracks.contains { ($0["type"] as? String) == "sub"
            && ($0["id"] as? Int) == renderedSubtitle?.id && ($0["selected"] as? Bool) == true }
        tracks = rawTracks.filter { !(($0["type"] as? String) == "sub" && ($0["id"] as? Int) == renderedSubtitle?.id) }.map {
            var raw = $0
            if renderedSelected, (raw["type"] as? String) == "sub" {
                raw["selected"] = (raw["id"] as? Int) == selectedSubtitleID
            }
            return MediaTrack(raw)
        }
        let audio = audioTracks.first(where: \.selected)?.id ?? 0
        if audio != selectedAudioID { activateAudio(audio) }
        let selected = subtitleTracks.first(where: \.selected)?.id ?? 0
        if selected != selectedSubtitleID { activateSubtitle(selected) }
    }

    @discardableResult
    func addSubtitle(_ url: URL) -> Bool {
        guard loaded else { notice = "Open a video before adding subtitles."; return false }
        let result = engine.command(["sub-add", url.path, "select"])
        guard result >= 0 else { notice = "Could not load these subtitles."; return false }
        if !record.externalSubtitles.contains(url.path) { record.externalSubtitles.append(url.path) }
        showSubtitles = true
        refreshTracks()
        if let selectedTrack, PlayerPreferences.shared.rememberTrackChoices {
            PlayerPreferences.shared.trackPreferences.rememberSubtitles(selectedTrack)
        }
        save()
        return true
    }

    func chooseSubtitle(_ id: Int, showFeedback: Bool = true, rememberChoice: Bool = true) {
        guard loaded, id == 0 || subtitleTracks.contains(where: { $0.id == id }) else { return }
        engine.set("sid", id == 0 ? "no" : "\(id)")
        activateSubtitle(id)
        if rememberChoice, PlayerPreferences.shared.rememberTrackChoices {
            PlayerPreferences.shared.trackPreferences.rememberSubtitles(selectedTrack)
        }
        if showFeedback {
            let label: String
            if let index = subtitleTracks.firstIndex(where: { $0.id == id }) {
                label = "Subtitles \(index + 1)/\(subtitleTracks.count) · \(subtitleTracks[index].title)"
            } else { label = "Subtitles off" }
            showIndicator(symbol: "captions.bubble", text: label)
        }
    }
    func cycleSubtitle() {
        guard loaded else { return }
        guard !subtitleTracks.isEmpty else {
            showIndicator(symbol: "captions.bubble", text: "No subtitle tracks"); return
        }
        let ids = [0] + subtitleTracks.map(\.id)
        let index = ids.firstIndex(of: selectedSubtitleID) ?? 0
        chooseSubtitle(ids[(index + 1) % ids.count])
    }
    private func activateSubtitle(_ id: Int) {
        removeRenderedSubtitle()
        styledTranscript = nil; cues = []
        selectedSubtitleID = id; selectedCueID = nil; resetAnchor()
        record.subtitleKey = selectedTrack?.key ?? "off"
        sync = selectedTrack.flatMap { record.syncByTrack[$0.key] } ?? SubtitleSync()
        _ = applySync()
        loadTranscript()
        save()
    }
    func chooseAudio(_ id: Int, showFeedback: Bool = true, rememberChoice: Bool = true) {
        guard loaded, audioTracks.contains(where: { $0.id == id }) else { return }
        engine.set("aid", "\(id)"); activateAudio(id)
        if rememberChoice, let track = audioTracks.first(where: { $0.id == id }), PlayerPreferences.shared.rememberTrackChoices {
            PlayerPreferences.shared.trackPreferences.rememberAudio(track)
        }
        if showFeedback, let index = audioTracks.firstIndex(where: { $0.id == id }) {
            showIndicator(symbol: "waveform", text: "Audio \(index + 1)/\(audioTracks.count) · \(audioTracks[index].title)")
        }
    }
    private func activateAudio(_ id: Int) {
        selectedAudioID = id
        record.audioKey = audioTracks.first(where: { $0.id == id })?.key
        audioDelay = record.audioKey.flatMap { record.audioDelayByTrack[$0] } ?? 0
        engine.set("audio-delay", "\(audioDelay)")
        save()
        detectIntro(); detectOutro()
    }
    func nudgeAudio(_ amount: Double) { setAudioDelay(((audioDelay + amount) * 10).rounded() / 10) }
    func resetAudioSync() { setAudioDelay(0) }
    private func setAudioDelay(_ delay: Double) {
        guard loaded, delay.isFinite else { return }
        guard let track = audioTracks.first(where: { $0.id == selectedAudioID }) else {
            showIndicator(symbol: "waveform", text: "No audio track selected"); return
        }
        audioDelay = delay
        record.audioDelayByTrack[track.key] = delay
        engine.set("audio-delay", "\(delay)")
        save()
        showIndicator(symbol: "waveform", text: String(format: "Audio %+.2f s", delay))
    }
    func cycleAudio() {
        guard loaded else { return }
        guard !audioTracks.isEmpty else {
            showIndicator(symbol: "waveform", text: "No audio tracks"); return
        }
        let index = audioTracks.firstIndex(where: { $0.id == selectedAudioID }) ?? -1
        chooseAudio(audioTracks[(index + 1) % audioTracks.count].id)
    }

    func toggleMute() { volume = volume == 0 ? lastUnmutedVolume : 0 }

    private func finishPlayback() {
        guard loaded, !handledEOF else { return }
        handledEOF = true; position = duration; paused = true
        engine.set("pause", "yes"); save()
        if showClipExport { stopClipPreview(); return }
        let behavior = PlayerPreferences.shared.nextFileBehavior
        if behavior == .history { showHistory(); return }
        guard behavior != .never, let current = media else { return }
        do {
            let queue = try FolderQueue(current: current)
            folderQueue = queue
            guard let next = adjacentFile(1, in: queue) else { return }
            if behavior == .always { open(next) }
            else { nextFilePrompt = NextFilePrompt(current: current, next: next) }
        } catch { notice = "Could not read the next file: \(error.localizedDescription)" }
    }

    func respondToNextFile(_ prompt: NextFilePrompt, loadNext: Bool, remember: Bool) {
        guard nextFilePrompt?.id == prompt.id, media == prompt.current, handledEOF else { return }
        nextFilePrompt = nil
        if remember { PlayerPreferences.shared.nextFileBehavior = loadNext ? .always : .history }
        if loadNext { open(prompt.next) }
        else { showHistory() }
    }
    func stepFrame(backward: Bool) {
        guard loaded, !isSeeking else { return }
        seekTracker = SeekTracker()
        engine.set("pause", "yes"); paused = true
        frameStepOrigin = position
        frameStepDeadline = ProcessInfo.processInfo.systemUptime + 3
        updateSamplingTimer()
        engine.command([backward ? "frame-back-step" : "frame-step"])
    }
    func navigateChapter(_ direction: Int) {
        guard !chapters.isEmpty else { return }
        let target = direction > 0 ? chapters.first(where: { $0.time > position + 0.1 })
            : chapters.last(where: { $0.time < position - 1 })
        if let target { seek(target.time); save() }
    }

    /// Whole seconds, plus tenths when another bookmark shares the second.
    func bookmarkClock(_ time: Double) -> String {
        guard bookmarkList.needsFraction(time) else { return clockTime(time) }
        return clockTime(time) + ".\(Int((time * 10).rounded(.down)) % 10)"
    }
    func bookmarkTitle(_ bookmark: Bookmark) -> String {
        bookmark.label.map { "\(bookmarkClock(bookmark.time))  \($0)" } ?? bookmarkClock(bookmark.time)
    }
    private var bookmarkPosition: Double { seekTracker.target ?? engine.number("time-pos") ?? position }

    /// The subtitle line on screen at that moment, otherwise a named chapter.
    private func automaticBookmarkLabel(at time: Double) -> String? {
        if sync.rate > 0, let cue = cues.first(where: {
            sync.videoTime(for: $0.start) <= time && time <= sync.videoTime(for: $0.end, cueStart: $0.start)
        }), let line = Bookmark.cleaned(cue.plainText) { return line }
        guard let chapter = chapters.last(where: { $0.time <= time })?.title,
              chapter.range(of: #"^Chapter \d+$"#, options: .regularExpression) == nil else { return nil }
        return chapter
    }

    private func commitBookmarks() {
        record.bookmarks = bookmarkList.items
        save()
        if let media { changeHistory { try $0.updateBookmarkCount(for: media, count: bookmarkList.items.count) } }
    }

    /// A typed `label` names a new bookmark or renames the one already at that time.
    func addBookmark(at requested: Double? = nil, label: String? = nil) {
        guard loaded else { return }
        guard duration.isFinite, duration > 0 else {
            showIndicator(symbol: "bookmark.slash", text: "Bookmarks need a known duration"); return
        }
        // The decoder can report the final frame slightly past the container's duration.
        let time = requested ?? min(duration, max(0, bookmarkPosition))
        let typed = Bookmark.cleaned(label)
        switch bookmarkList.add(time, label: typed ?? automaticBookmarkLabel(at: time), explicitLabel: typed != nil, duration: duration) {
        case .invalid:
            showIndicator(symbol: "bookmark.slash", text: "That time can't be bookmarked")
        case .existing(let bookmark, let relabeled):
            if relabeled { commitBookmarks() }
            showIndicator(symbol: "bookmark.fill", text: (relabeled ? "Renamed bookmark " : "Already bookmarked at ") + bookmarkClock(bookmark.time),
                          chapterName: bookmark.label)
        case .added(let bookmark):
            commitBookmarks()
            showIndicator(symbol: "bookmark.fill", text: "Bookmarked \(bookmarkClock(bookmark.time))", chapterName: bookmark.label)
        }
    }

    /// Without a time, removes the bookmark nearest the playhead, so a mistaken one can be taken back.
    func removeBookmark(at requested: Double? = nil) {
        guard loaded else { return }
        guard let bookmark = bookmarkList.nearest(to: requested ?? bookmarkPosition, within: requested == nil ? 3 : BookmarkList.tolerance) else {
            showIndicator(symbol: "bookmark.slash", text: bookmarkList.isEmpty ? "No bookmarks" : "No bookmark here"); return
        }
        let time = bookmarkClock(bookmark.time)
        bookmarkList.remove(at: bookmark.time)
        removedBookmarks = [bookmark]
        commitBookmarks()
        showIndicator(symbol: "bookmark.slash", text: "Removed bookmark \(time)", chapterName: bookmark.label)
    }

    func removeAllBookmarks() {
        guard loaded, !bookmarkList.isEmpty else { return }
        removedBookmarks = bookmarkList.removeAll()
        commitBookmarks()
        showIndicator(symbol: "bookmark.slash", text: removedBookmarks.count == 1 ? "Removed 1 bookmark" : "Removed \(removedBookmarks.count) bookmarks")
    }

    func restoreRemovedBookmarks() {
        guard loaded, !removedBookmarks.isEmpty else { return }
        let count = removedBookmarks.count
        bookmarkList.restore(removedBookmarks)
        removedBookmarks = []
        commitBookmarks()
        showIndicator(symbol: "bookmark.fill", text: count == 1 ? "Restored 1 bookmark" : "Restored \(count) bookmarks")
    }

    func beginEditingBookmark(at time: Double) {
        guard loaded, !showBookmarkTime, let bookmark = bookmarkList.nearest(to: time, within: BookmarkList.tolerance) else { return }
        editingBookmark = bookmark
        showBookmarkTime = true
    }

    /// Applies the edit sheet. An empty label clears it.
    func editBookmark(_ original: Bookmark, time: Double, label: String?) {
        guard loaded else { return }
        var edited = bookmarkList
        guard edited.remove(at: original.time) != nil else { return }
        guard case .added(let bookmark) = edited.add(time, label: label, duration: duration) else {
            showIndicator(symbol: "bookmark.slash", text: "Already bookmarked at \(bookmarkClock(time))"); return
        }
        guard bookmark != original else { return }
        bookmarkList = edited
        commitBookmarks()
        showIndicator(symbol: "bookmark.fill", text: "Bookmark \(bookmarkClock(bookmark.time))", chapterName: bookmark.label)
    }

    func jumpToBookmark(_ time: Double) {
        guard loaded, let bookmark = bookmarkList.nearest(to: time, within: BookmarkList.tolerance) else { return }
        seek(bookmark.time, showFeedback: false); visitedBookmark = bookmark.time; save()
        showIndicator(symbol: "bookmark.fill", text: "Bookmark \(bookmarkClock(bookmark.time))",
                      progress: duration > 0 ? bookmark.time / duration : 0, chapterName: bookmark.label)
    }

    func navigateBookmark(_ direction: Int) {
        guard loaded, direction == -1 || direction == 1 else { return }
        let current = bookmarkPosition
        let target = direction > 0 ? bookmarkList.next(after: current)
            : bookmarkList.previous(before: current, visited: visitedBookmark)
        guard let target else {
            showIndicator(symbol: "bookmark", text: bookmarkList.isEmpty ? "No bookmarks"
                          : direction > 0 ? "No next bookmark" : "No previous bookmark")
            return
        }
        jumpToBookmark(target.time)
    }

    /// The bookmarks on either side of the playhead bound a clip.
    var bookmarkClipRange: (start: Double, end: Double)? {
        guard canExportClip, let pair = bookmarkList.surrounding(seekTracker.target ?? position) else { return nil }
        return (pair.start.time, pair.end.time)
    }
    func clipBetweenBookmarks() {
        guard !showClipExport, !clipExporter.running, let range = bookmarkClipRange else { return }
        clipStart = range.start; clipEnd = range.end
        openClipExport()
    }
    func applySubtitleAppearance() {
        let p = PlayerPreferences.shared
        engine.set("sub-font", p.subtitleFont.isEmpty ? "sans-serif" : p.subtitleFont)
        engine.set("sub-font-size", "\(p.subtitleSize)")
        engine.set("sub-outline-size", "\(p.subtitleOutline)")
        engine.set("sub-border-style", p.subtitleBackground > 0 ? "background-box" : "outline-and-shadow")
        engine.set("sub-back-color", "0.0/0.0/0.0/\(p.subtitleBackground)")
        updateSubtitlePosition()
    }

    func setPictureInPictureSubtitleClearance(height: CGFloat, visibility: Double, controlsHeight: CGFloat) {
        pictureInPictureVideoHeight = height
        pictureInPictureHUDHeight = visibility * (controlsHeight + 8)
        updateSubtitlePosition()
    }

    private func updateSubtitlePosition() {
        let preferences = PlayerPreferences.shared
        let height = isPictureInPicture ? pictureInPictureVideoHeight : fullscreenVideoHeight
        let obstruction = isPictureInPicture ? pictureInPictureHUDHeight
            : isFullscreen ? fullscreenHUD.progress * (fullscreenHUDHeight + 8) : 0
        // sub-pos uses screen-height percentages. Leave an extra 8 points above
        // the HUD, and never lower subtitles the user has already placed higher.
        let avoidingHUD = height > 0 && obstruction > 0
        let ceiling = avoidingHUD ? max(0, 100 * (1 - obstruction / height)) : 100
        let position = min(preferences.subtitlePosition, ceiling)
        if appliedSubtitlePosition != position {
            appliedSubtitlePosition = position
            engine.setAsync("sub-pos", "\(position)")
        }
        // ASS ignores sub-pos with overrides disabled. "yes" enables placement
        // while retaining script fonts/styles; restore the user's mode on hide.
        let override = preferences.overrideASS ? "force" : avoidingHUD ? "yes" : "no"
        if appliedASSOverride != override {
            appliedASSOverride = override
            engine.setAsync("sub-ass-override", override)
        }
    }

    func togglePause() {
        guard loaded else { return }
        if isPreviewingClip { stopClipPreview(); return }
        if engine.flag("eof-reached") { seek(0, showFeedback: false) }
        paused = !engine.flag("pause"); engine.set("pause", paused ? "yes" : "no")
        if paused { sample(); save() }
        showIndicator(symbol: paused ? "pause.fill" : "play.fill", text: paused ? "Paused" : "Playing")
    }
    func seek(_ seconds: Double, showFeedback: Bool = true, forward: Bool? = nil) {
        guard loaded, seconds.isFinite else { return }
        if isPreviewingClip { stopClipPreview() }
        nextFilePrompt = nil
        handledEOF = false
        visitedBookmark = nil
        let target = max(0, min(duration, seconds))
        let forward = forward ?? (target >= (seekTracker.target ?? engine.number("time-pos") ?? position))
        if seekTracker.target != target {
            guard engine.command(["seek", "\(target)", "absolute+exact"]) >= 0 else { return }
            seekTracker.request(target, at: ProcessInfo.processInfo.systemUptime)
        }
        position = target
        updateSamplingTimer()
        playbackDiscontinuity.send()
        if showFeedback {
            showIndicator(symbol: forward ? "forward.fill" : "backward.fill",
                          text: "\(clockTime(target)) / \(clockTime(duration))", progress: duration > 0 ? target / duration : 0,
                          chapterName: chapters.last(where: { $0.time <= target })?.title)
        }
    }
    func skip(_ seconds: Double) {
        guard seconds != 0 else { return }
        seek((seekTracker.target ?? position) + seconds, forward: seconds > 0)
    }

    func setScrubbing(_ editing: Bool) {
        guard loaded else { return }
        if editing {
            if resumeAfterScrub == nil { resumeAfterScrub = !engine.flag("pause") }
            cancelScrubPreview()
            isSeeking = true
            engine.set("pause", "yes")
            paused = true
            lastScrubSeekTime = -.infinity
        } else {
            let target = position
            cancelScrubPreview()
            isSeeking = false
            seek(target, forward: scrubForward)
            if let resume = resumeAfterScrub {
                engine.set("pause", resume ? "no" : "yes")
                paused = !resume
                resumeAfterScrub = nil
            }
            save()
        }
    }

    func scrub(to seconds: Double) {
        guard loaded, seconds.isFinite else { return }
        guard isSeeking else { seek(seconds); save(); return }
        let target = max(0, min(duration, seconds))
        if target != position { scrubForward = target > position }
        position = target
        scrubTarget = target
        guard scrubTimer == nil else { return }
        // Keep only the latest pointer position instead of queuing every mouse movement.
        let delay = max(0, 0.08 - (ProcessInfo.processInfo.systemUptime - lastScrubSeekTime))
        if delay == 0 { previewScrub() }
        else {
            let timer = Timer(timeInterval: delay, repeats: false) { [weak self] _ in self?.previewScrub() }
            scrubTimer = timer
            RunLoop.main.add(timer, forMode: .common)
        }
    }

    private func previewScrub() {
        let target = scrubTarget
        cancelScrubPreview()
        guard isSeeking, let target else { return }
        seek(target, showFeedback: false)
        lastScrubSeekTime = ProcessInfo.processInfo.systemUptime
    }

    private func cancelScrubPreview() {
        scrubTimer?.invalidate(); scrubTimer = nil; scrubTarget = nil
    }

    func nudge(_ amount: Double) {
        guard selectedTrack != nil else { return }
        sync.offset += amount; resetAnchor(); saveSync()
        showIndicator(symbol: "captions.bubble", text: String(format: "Subtitles %+.2f s", sync.offset))
    }
    func resetSync() { sync = SubtitleSync(); resetAnchor(); saveSync() }
    func applyVisualSubtitleSync(_ value: SubtitleSync) {
        guard selectedTrack != nil, value.offset.isFinite, value.rate.isFinite, (0.1...10).contains(value.rate), value != sync else { return }
        visualSyncUndo = (sync, value, mediaSession, selectedSubtitleID)
        sync = value; resetAnchor(); saveSync()
    }
    func undoVisualSubtitleSync() {
        guard canUndoVisualSubtitleSync, let undo = visualSyncUndo else { return }
        sync = undo.before; visualSyncUndo = nil; resetAnchor(); saveSync()
    }
    func matchSelected(secondPoint: Bool = false) {
        guard let cue = selectedCue else { return }
        let now = engine.number("time-pos") ?? position
        if secondPoint, let first = firstAnchor {
            guard let correction = SubtitleSync.matching(firstSubtitle: first.subtitle, firstVideo: first.video,
                secondSubtitle: cue.start, secondVideo: now - sync.shift(at: cue.start)) else {
                notice = "Choose a different line farther into the video, and pause at the moment it is spoken."; return
            }
            var value = sync
            value.rate = correction.rate; value.offset = correction.offset
            sync = value
        } else {
            firstAnchor = (cue.start, now - sync.shift(at: cue.start)); hasFirstAnchor = true
            var value = sync
            value.rate = 1; value.offset = now - cue.start - sync.shift(at: cue.start)
            sync = value
        }
        saveSync()
    }
    private func resetAnchor() { firstAnchor = nil; hasFirstAnchor = false }
    private func removeRenderedSubtitle() {
        guard let renderedSubtitle else { return }
        self.renderedSubtitle = nil
        engine.command(["sub-remove", "\(renderedSubtitle.id)"])
        try? FileManager.default.removeItem(at: renderedSubtitle.file)
    }
    @discardableResult private func applySync() -> Bool {
        guard !sync.shifts.isEmpty else {
            if renderedSubtitle != nil {
                engine.set("sid", selectedSubtitleID == 0 ? "no" : "\(selectedSubtitleID)")
                removeRenderedSubtitle()
            }
            engine.set("sub-delay", "\(sync.offset)"); engine.set("sub-speed", "\(sync.rate)")
            return true
        }
        // Restoring a track waits for its original cues and styled source.
        guard !cues.isEmpty else { return true }
        let file = FileManager.default.temporaryDirectory.appendingPathComponent("player-sync-\(UUID().uuidString)")
            .appendingPathExtension(canExportStyledSubtitles ? "ass" : "srt")
        do {
            let contents: String
            if canExportStyledSubtitles {
                guard let styledTranscript else { throw PlayerError.message("Could not read the styled subtitles. Try selecting the track again.") }
                contents = try ASSExport.retime(styledTranscript, sync: sync)
            } else { contents = Subtitles.exportSRT(cues, sync: sync) }
            try contents.write(to: file, atomically: true, encoding: .utf8)
            guard engine.command(["sub-add", file.path, "select"]) >= 0,
                  let raw = engine.tracks().first(where: { ($0["external-filename"] as? String) == file.path }),
                  let id = raw["id"] as? Int else { throw PlayerError.message("Could not apply the subtitle shift.") }
            removeRenderedSubtitle()
            renderedSubtitle = (id, file)
            engine.set("sub-delay", "0"); engine.set("sub-speed", "1")
            return true
        } catch {
            try? FileManager.default.removeItem(at: file)
            notice = error.localizedDescription
            return false
        }
    }
    private func saveSync() {
        guard let track = selectedTrack else { return }
        guard applySync() else {
            sync = record.syncByTrack[track.key] ?? SubtitleSync()
            visualSyncUndo = nil
            return
        }
        record.syncByTrack[track.key] = sync
        save()
    }

    @Published private(set) var exportingSubtitles = false
    var canExportStyledSubtitles: Bool {
        guard let track = selectedTrack else { return false }
        return ["ass", "ssa"].contains(track.codec.lowercased())
            || track.externalFile.map { ["ass", "ssa"].contains(URL(fileURLWithPath: $0).pathExtension.lowercased()) } == true
    }
    func exportSubtitles(preserveStyles: Bool = false) {
        guard !exportingSubtitles, let media, let track = selectedTrack,
              preserveStyles ? canExportStyledSubtitles : !cues.isEmpty else { return }
        let correction = sync
        let originalSSA = track.externalFile.map { URL(fileURLWithPath: $0).pathExtension.lowercased() == "ssa" } == true
        let ext = preserveStyles ? (originalSSA ? "ssa" : "ass") : "srt"
        let plainContents = preserveStyles ? "" : Subtitles.exportSRT(cues, sync: correction)
        let panel = NSSavePanel()
        panel.allowedContentTypes = [UTType(filenameExtension: ext) ?? .plainText]
        panel.nameFieldStringValue = "\(media.deletingPathExtension().lastPathComponent).synced.\(ext)"
        panel.begin { [weak self] response in
            guard response == .OK, let url = panel.url, let self else { return }
            self.exportingSubtitles = true
            DispatchQueue.global(qos: .userInitiated).async { [weak self] in
                var failure: String?
                do {
                    let contents = preserveStyles
                        ? try ASSExport.retime(SubtitleFileExport.styledSource(media: media, track: track), sync: correction)
                        : plainContents
                    try contents.write(to: url, atomically: true, encoding: .utf8)
                } catch { failure = error.localizedDescription }
                let message = failure
                DispatchQueue.main.async { [weak self] in
                    self?.exportingSubtitles = false
                    if let message { self?.notice = message }
                }
            }
        }
    }

    private func loadTranscript() {
        let generation = UUID(); transcriptGeneration = generation
        cancelExtraction()
        cues = []
        guard let track = selectedTrack, let media else {
            transcriptStatus = "Choose a subtitle track or open a subtitle file."; return
        }
        transcriptStatus = "Reading subtitle lines…"
        let styled = canExportStyledSubtitles
        let input = track.externalFile.map { URL(fileURLWithPath: $0) } ?? media
        let process = Process(); extraction = process
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            var parsed: [SubtitleCue] = []
            if track.externalFile != nil, ["srt", "vtt"].contains(input.pathExtension.lowercased()),
               let data = try? Data(contentsOf: input), let text = Subtitles.decode(data) { parsed = Subtitles.parse(text) }
            else {
                let executable = ExternalTool.path("ffmpeg")
                if let executable {
                    let temporary = FileManager.default.temporaryDirectory.appendingPathComponent("player-\(generation).srt")
                    defer { try? FileManager.default.removeItem(at: temporary) }
                    process.executableURL = URL(fileURLWithPath: executable)
                    process.arguments = ["-nostdin", "-v", "error", "-i", input.path, "-map",
                        track.externalFile == nil ? "0:\(track.streamIndex ?? 0)" : "0:s:0", "-c:s", "srt", "-y", temporary.path]
                    process.standardOutput = FileHandle.nullDevice; process.standardError = FileHandle.nullDevice
                    do {
                        try process.run(); process.waitUntilExit()
                        if process.terminationStatus == 0, let text = try? String(contentsOf: temporary) { parsed = Subtitles.parse(text) }
                    } catch { /* Nudging remains available when text extraction is unavailable. */ }
                }
            }
            let result = parsed
            let styledSource = styled ? try? SubtitleFileExport.styledSource(media: media, track: track) : nil
            DispatchQueue.main.async {
                guard let self, self.transcriptGeneration == generation else { return }
                self.extraction = nil; self.styledTranscript = styledSource; self.cues = result
                if !self.sync.shifts.isEmpty { self.applySync() }
                self.transcriptStatus = result.isEmpty
                    ? "No readable text in this track. You can still adjust and save its timing below. Image subtitles cannot be exported as SRT."
                    : "\(result.count) lines"
            }
        }
    }

    private func updateSamplingTimer() {
        let needed = !shuttingDown && loaded && (!paused || isSeeking || seekTracker.target != nil || frameStepDeadline != nil)
        guard needed else { timer?.invalidate(); timer = nil; return }
        guard timer == nil else { return }
        let timer = Timer(timeInterval: 0.2, repeats: true) { [weak self] _ in self?.sample() }
        timer.tolerance = 0.02
        self.timer = timer
        RunLoop.main.add(timer, forMode: .common)
    }

    private func sample() {
        guard loaded, !shuttingDown else { return }
        sampleCount += 1
        defer { updateSamplingTimer() }
        let wasSettling = seekTracker.target != nil
        var completedDiscontinuity = false
        let state = engine.playbackState
        let sampledPosition = seekTracker.sample(engine.number("time-pos") ?? position,
            seeking: state.seeking, at: ProcessInfo.processInfo.systemUptime)
        let nextDuration = state.duration ?? duration
        if duration != nextDuration { duration = nextDuration }
        let atEnd = state.atEnd
        let finished = !isSeeking && seekTracker.target == nil && atEnd
        // A held final frame starts before the file's duration. Keep completed
        // progress at the endpoint on every poll, not just the first EOF event.
        let nextPosition = finished ? duration : sampledPosition
        if !isSeeking && position != nextPosition { position = nextPosition }
        let wasPaused = paused, nextPaused = state.paused
        if paused != nextPaused { paused = nextPaused }
        if let deadline = frameStepDeadline,
           position != frameStepOrigin || ProcessInfo.processInfo.systemUptime >= deadline {
            frameStepDeadline = nil; frameStepOrigin = nil
            completedDiscontinuity = true
            playbackDiscontinuity.send()
        }
        if wasSettling && seekTracker.target == nil {
            completedDiscontinuity = true
            playbackDiscontinuity.send()
        }
        if finished { finishPlayback() }
        else if !atEnd { handledEOF = false }
        if !finished && !showClipExport { autoSkipDetectedSegment() }
        if (!wasPaused && paused) || (paused && completedDiscontinuity)
            || (!paused && Date().timeIntervalSince(lastSave) >= 15) { save() }
    }
    private func cancelExtraction() {
        if let extraction, extraction.isRunning { extraction.terminate() }
        extraction = nil
    }
    func save() {
        guard loaded, let media else { return }
        saveCount += 1
        // Merely opening a file must not erase its previous progress.
        if WatchProgress.percent(position: position, duration: duration) != nil {
            record.position = position; record.duration = duration
        }
        if showEpisodes { episodeRecords[media] = record }
        do {
            _ = try store.save(record, for: media)
        } catch { notice = "Playback settings could not be saved: \(error.localizedDescription)" }
        if metadataEnabled { finder.saveProgress(media: media, position: position, duration: duration) }
        let chapterTitle = chapters.last { $0.time <= record.position }?.title
        changeHistory { try $0.updateProgress(for: media, position: record.position, duration: duration > 0 ? duration : record.duration, chapterTitle: chapterTitle) }
        lastSave = Date()
    }
    func shutdown(completion: @escaping () -> Void) {
        stopClipPreview()
        segmentAnalyses.values.forEach { $0.cancel() }
        sample(); save(); shuttingDown = true; timer?.invalidate(); timer = nil; indicatorTimer?.invalidate(); cancelExtraction()
        removeRenderedSubtitle()
        nextFilePrompt = nil
        cancelScrubPreview()
        clipExporter.shutdown { [self] in finder.flush(completion: completion) }
    }

    private func resetIntro() {
        segmentAnalyses.values.forEach { $0.cancel() }; episodeSegments = [:]
        automaticallySkipped = []
    }
    func detectIntro(reset: Bool = false) { detectSegment(.intro, reset: reset) }
    func detectOutro(reset: Bool = false) { detectSegment(.outro, reset: reset) }
    private func detectSegment(_ kind: EpisodeSegmentKind, reset: Bool) {
        guard let analysis = segmentAnalyses[kind] else { return }
        analysis.cancel(); episodeSegments[kind] = SegmentState()
        guard loaded, let media, IntroAnalysis.isVideo(media), let identity = IntroMediaIdentity(url: media) else { return }
        if reset {
            do { try introStore.clearOverride(for: identity, kind: kind) }
            catch { return }
        }
        if introStore.override(for: identity, kind: kind)?.source == .dismissed {
            episodeSegments[kind] = SegmentState(dismissed: true); return
        }
        if let fixed = smokeTestSegments?[kind] {
            episodeSegments[kind] = SegmentState(interval: fixed); return
        }
        let embeddedTracks = audioTracks.filter { $0.externalFile == nil }
        guard let track = audioTracks.first(where: { $0.id == selectedAudioID }), let stream = track.streamIndex,
              track.externalFile == nil else { return }
        let session = mediaSession, trackKey = track.key
        episodeSegments[kind] = SegmentState(analyzing: true)
        analysis.analyze(.init(media: media, stream: stream, audioOrdinal: embeddedTracks.firstIndex(where: { $0.id == track.id }) ?? 0,
                              language: track.language, trackKey: trackKey, duration: duration, kind: kind,
                              audioTrackCount: embeddedTracks.count)) { [weak self] result in
            guard let self, self.mediaSession == session, self.audioTracks.first(where: { $0.id == self.selectedAudioID })?.key == trackKey else { return }
            self.episodeSegments[kind] = SegmentState(interval: result.interval)
        }
    }
    func skipCurrentSegment() {
        guard let kind = skippableSegment else { return }
        skipSegment(kind)
    }
    func skipSegment(_ kind: EpisodeSegmentKind) {
        guard canSkipSegment(kind), let interval = playbackSegment(kind) else { return }
        automaticallySkipped.insert(kind)
        seek(interval.end); save()
        showIndicator(symbol: "forward.end.fill", text: "\(kind.title) skipped")
    }
    private func autoSkipDetectedSegment() {
        guard loaded, !paused, !isSeeking, seekTracker.target == nil, !engine.playbackState.seeking else { return }
        let preferences = PlayerPreferences.shared
        for kind in EpisodeSegmentKind.allCases {
            let enabled = kind == .intro ? preferences.autoSkipIntros : preferences.autoSkipOutros
            guard enabled, !automaticallySkipped.contains(kind), canSkipSegment(kind) else { continue }
            skipSegment(kind)
            return
        }
    }
    func dismissIntro() { dismissSegment(.intro) }
    func dismissOutro() { dismissSegment(.outro) }
    func dismissSegment(_ kind: EpisodeSegmentKind) {
        guard let media, let identity = IntroMediaIdentity(url: media) else { return }
        do { try introStore.saveOverride(.init(interval: nil, source: .dismissed), for: identity, kind: kind) }
        catch { return }
        segmentAnalyses[kind]?.cancel(); episodeSegments[kind] = SegmentState(dismissed: true)
    }

}

func clockTime(_ seconds: Double) -> String {
    guard seconds.isFinite else { return "0:00" }
    let total = max(0, Int(seconds))
    return total >= 3600 ? String(format: "%d:%02d:%02d", total / 3600, total / 60 % 60, total % 60)
        : String(format: "%d:%02d", total / 60, total % 60)
}
