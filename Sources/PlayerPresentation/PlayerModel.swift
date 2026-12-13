import Foundation
import Observation
import PlayerCore
import PlayerEngine

/// Platform-independent player state and behavior. Views on each platform observe it;
/// it reaches the OS only through `PlatformEnvironment`.
@Observable
package final class PlayerModel {
    package let engine: PlaybackEngine
    @ObservationIgnored package let environment: PlatformEnvironment
    @ObservationIgnored package let settings: PlaybackSettings
    @ObservationIgnored private var scheduler: MainScheduler { environment.scheduler }
    @ObservationIgnored private var capabilities: PlatformCapabilities { environment.capabilities }
    @ObservationIgnored private let store: RecordStore
    @ObservationIgnored private let historyStore: PlaybackHistoryStore?
    @ObservationIgnored package var fileManagerProgress: FileManagerProgressService { environment.fileManagerProgress }
    private var record = PlaybackRecord()
    package private(set) var loaded = false { didSet { updateSamplingTimer(); updatePlaybackActivity() } }
    private var handledEOF = false
    package var nextFilePrompt: NextFilePrompt?
    private var lastUnmutedVolume: Double = 80
    @ObservationIgnored private var settingsCoalescer: Coalescer<Void>?
    @ObservationIgnored private var settingsSubscription: SchedulerToken?
    @ObservationIgnored private var appliedRenderingQuality: VideoRenderingProfile?
    @ObservationIgnored private var wasOnACPower: Bool
    @ObservationIgnored private var powerSource: PowerSourceService { environment.powerSource }
    package private(set) var chapters: [MediaChapter] = []
    package private(set) var bookmarkList = BookmarkList()
    package var bookmarks: [Double] { bookmarkList.times }
    /// The last removal, kept for this media session so it can be put back.
    package private(set) var removedBookmarks: [Bookmark] = []
    /// Bookmarks need a loaded file with a known duration.
    package var canBookmark: Bool { loaded && duration > 0 }
    package var canJumpToTime: Bool { media != nil && duration > 0 }
    package var hasChapters: Bool { media != nil && !chapters.isEmpty }
    package var canRestoreBookmarks: Bool { loaded && !removedBookmarks.isEmpty }
    /// The bookmark navigation last landed on; cleared by any other seek.
    private var visitedBookmark: Double?
    private var pendingStart: Double?
    @ObservationIgnored private let introStore: IntroStore
    private var automaticallySkipped: Set<EpisodeSegmentKind> = []
    @ObservationIgnored private lazy var segmentAnalyses: [EpisodeSegmentKind: IntroAnalysis] = [
        .intro: IntroAnalysis(store: introStore, deliver: { [scheduler] in scheduler.perform($0) }),
        .outro: IntroAnalysis(store: introStore, deliver: { [scheduler] in scheduler.perform($0) })
    ]
    private struct SegmentState {
        var interval: IntroInterval?
        var dismissed = false
        var analyzing = false
    }
    private var episodeSegments: [EpisodeSegmentKind: SegmentState] = [:]
    /// Smoke tests only: fixed segments stand in for audio detection.
    package var smokeTestSegments: [EpisodeSegmentKind: IntroInterval]?
    package var introDismissed: Bool { episodeSegments[.intro]?.dismissed == true }
    package var outroDismissed: Bool { episodeSegments[.outro]?.dismissed == true }
    package var analyzingIntro: Bool { episodeSegments[.intro]?.analyzing == true }
    package var analyzingOutro: Bool { episodeSegments[.outro]?.analyzing == true }
    package var playbackIntro: IntroInterval? { playbackSegment(.intro) }
    package var playbackOutro: IntroInterval? { playbackSegment(.outro) }
    private func playbackSegment(_ kind: EpisodeSegmentKind) -> IntroInterval? {
        guard let state = episodeSegments[kind], let interval = state.interval else { return nil }
        // Segments come from audio fingerprints, so they follow the track's delay.
        let adjusted = IntroInterval(start: max(0, interval.start + audioDelay), end: min(duration, interval.end + audioDelay))
        return adjusted.isValid(duration: duration) ? adjusted : nil
    }
    private func canSkipSegment(_ kind: EpisodeSegmentKind) -> Bool {
        guard loaded, !isSeeking, let interval = playbackSegment(kind),
              interval.contains(position) else { return false }
        // Paused exact seeks can settle just before the requested timestamp.
        // Do not offer another skip for the final fraction of a second.
        return interval.end - position > 0.1
    }
    package var canSkipIntro: Bool { canSkipSegment(.intro) }
    package var canSkipOutro: Bool { canSkipSegment(.outro) }
    package var skippableSegment: EpisodeSegmentKind? { canSkipIntro ? .intro : canSkipOutro ? .outro : nil }
    private var pendingMedia: URL?
    private var seekTracker = SeekTracker()
    @ObservationIgnored private var scrubTimer: SchedulerToken?
    private var scrubTarget: Double?
    private var lastScrubSeekTime: TimeInterval = -.infinity
    private var scrubForward = true
    private var resumeAfterScrub: Bool?
    @ObservationIgnored private var timer: SchedulerToken?
    private var shuttingDown = false
    private var frameStepOrigin: Double?
    private var frameStepDeadline: TimeInterval?
    package var isSamplingPlayback: Bool { timer != nil }
    package private(set) var sampleCount = 0
    package private(set) var saveCount = 0
    package let playbackProgress = PlaybackProgress()
    package let playbackDiscontinuity = Signal()
    @ObservationIgnored private var indicatorTimer: SchedulerToken?
    private var lastSave = Date()
    private var transcriptGeneration = UUID()
    @ObservationIgnored private var extraction: Process?
    private var styledTranscript: String?
    private var renderedSubtitle: (id: Int, file: URL)?
    private var firstAnchor: (subtitle: Double, video: Double)?
    private let metadataEnabled: Bool

    package var media: URL?
    package private(set) var history: [PlaybackHistoryEntry] = []
    package private(set) var folderQueue: FolderQueue?
    package private(set) var episodeOrder: TVmazeEpisodeOrder?
    package let episodePanelVisibility = HUDVisibility(scheduler: nil)
    package var showEpisodes = false {
        didSet {
            episodePanelVisibility.setVisible(showEpisodes, animated: media != nil)
            if showEpisodes { showSubtitles = false; refreshEpisodes() }
        }
    }
    package private(set) var episodeRecords: [URL: PlaybackRecord] = [:]
    package private(set) var episodesLoading = false
    package private(set) var episodesError: String?
    private var episodeLoadID = UUID()

    package func refreshEpisodes() {
        guard let media else { return }
        let id = UUID(); episodeLoadID = id
        do { folderQueue = try FolderQueue(current: media) }
        catch { episodesLoading = false; episodesError = "Could not read this folder: \(error.localizedDescription)"; return }
        episodesError = nil; episodesLoading = true
        let files = folderQueue?.files ?? []
        let storage = environment.storage, scheduler = self.scheduler
        DispatchQueue.global(qos: .utility).async { [weak self] in
            let store = RecordStore(directory: storage.playbackRecords, attribute: storage.playbackAttribute)
            let records = Dictionary(uniqueKeysWithValues: files.map { ($0, store.load(for: $0)) })
            scheduler.perform { [weak self] in
                guard let self, self.episodeLoadID == id else { return }
                self.episodeRecords = records
                if let current = self.media { self.episodeRecords[current] = self.record }
                self.episodesLoading = false
            }
        }
    }
    package func openEpisode(_ url: URL) {
        guard url != media, folderQueue?.files.contains(url) == true else { return }
        open(url)
    }
    package func episodes(matching query: String) -> [URL] {
        let search = WordSearch(query)
        return (folderQueue?.files ?? []).filter { search.isEmpty || search.matches($0.deletingPathExtension().lastPathComponent) }
    }
    package var position: Double {
        get { playbackProgress.position }
        set {
            guard playbackProgress.position != newValue else { return }
            playbackProgress.position = newValue
            updateActiveCue()
        }
    }
    package var duration: Double = 0
    package var paused = true { didSet { updateSamplingTimer(); updatePlaybackActivity() } }
    package var volume: Double = 80 {
        didSet {
            engine.set("volume", "\(volume)")
            if volume > 0 { lastUnmutedVolume = volume }
            let preferences = settings
            preferences.storedVolume = volume
            preferences.unmutedVolume = lastUnmutedVolume
            if loaded {
                showIndicator(symbol: volume == 0 ? "speaker.slash.fill" : "speaker.wave.2.fill",
                              text: volume == 0 ? "Muted" : "Volume \(Int(volume.rounded()))%", progress: volume / 100)
            }
        }
    }
    package var tracks: [MediaTrack] = [] { didSet { updatePlaybackActivity() } }
    package var selectedSubtitleID = 0
    package var selectedAudioID = 0
    package private(set) var audioDelay: Double = 0
    package var cues: [SubtitleCue] = [] { didSet { rebuildTranscript(); cueIndexDirty = true; updateActiveCue() } }
    package private(set) var filteredCues: [SubtitleCue] = []
    package private(set) var transcriptRows: [SubtitleTranscriptRow] = []
    package private(set) var activeCueIDs: Set<Int> = []
    package private(set) var currentCueID: Int?
    private var cueText: [Int: String] = [:]
    private var cueIndex = TranscriptCueIndex()
    private var cueIndexDirty = true
    package private(set) var transcriptFocusUpdateCount = 0
    package var selectedCueID: Int?
    package var sync = SubtitleSync() { didSet { rebuildTranscriptRows(); cueIndexDirty = true; updateActiveCue() } }
    package let subtitlePanelVisibility = HUDVisibility(scheduler: nil)
    package var showSubtitles = false {
        didSet {
            subtitlePanelVisibility.setVisible(showSubtitles, animated: media != nil)
            if showSubtitles { updateActiveCue(); showEpisodes = false }
        }
    }
    package let visualSubtitlePanelVisibility = HUDVisibility(scheduler: nil)
    package var showVisualSubtitleSync = false {
        didSet { visualSubtitlePanelVisibility.setVisible(showVisualSubtitleSync, animated: media != nil) }
    }
    private var visualSyncUndo: (before: SubtitleSync, after: SubtitleSync, session: UUID, track: Int)?
    package var canUndoVisualSubtitleSync: Bool {
        guard let undo = visualSyncUndo else { return false }
        return undo.session == mediaSession && undo.track == selectedSubtitleID && undo.after == sync
    }
    package var showOnlineSubtitles = false
    package var onOpenOpenSubtitlesSettings: (() -> Void)?
    package private(set) var mediaSession = UUID()
    package var showJumpToTime = false
    package var showBookmarkTime = false { didSet { if !showBookmarkTime { editingBookmark = nil } } }
    /// Set while the bookmark sheet is renaming or moving an existing bookmark.
    package private(set) var editingBookmark: Bookmark?
    package let clipPanelVisibility = HUDVisibility(scheduler: nil)
    package var showClipExport = false {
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
    package private(set) var isPreviewingClip = false
    @ObservationIgnored private var clipPreviewTimer: SchedulerToken?
    package var clipFrameStep: Double {
        let fps = engine.number("estimated-vf-fps") ?? 30
        return fps.isFinite && fps >= 1 && fps <= 240 ? 1 / fps : 1 / 30
    }
    package func stopClipPreview() {
        clipPreviewTimer?.cancel(); clipPreviewTimer = nil
        if isPreviewingClip { engine.set("pause", "yes"); paused = true }
        isPreviewingClip = false
    }
    package func previewClip() {
        if isPreviewingClip { stopClipPreview(); return }
        guard showClipExport, clipExporter.source?.media == media, let selection = clipExporter.selection else { return }
        seek(selection.start, showFeedback: false)
        isPreviewingClip = true; engine.set("pause", "no"); paused = false
        let session = mediaSession, began = Date()
        var armed = false
        clipPreviewTimer = scheduler.repeating(every: 0.03, tolerance: 0.003) { [weak self] in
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
    }
    package func adjustClipEdge(_ edge: ClipSelection.Edge, to time: Double) {
        guard !clipExporter.running, clipExporter.outputs.isEmpty,
              clipExporter.source?.media == media, var selection = clipExporter.selection else { return }
        stopClipPreview(); engine.set("pause", "yes"); paused = true
        selection.set(edge, to: time, step: clipFrameStep); clipExporter.setSelection(selection)
        seek(edge == .start ? selection.start : max(selection.start, selection.end - clipFrameStep), showFeedback: false)
    }
    package private(set) var clipStart: Double?
    package private(set) var clipEnd: Double?
    package let clipExporter: ClipExportController
    package var canExportClip: Bool { loaded && duration.isFinite && duration > 0 && (clipSource?.modes.isEmpty == false) }
    private var clipSource: ClipExportSource? {
        guard let media else { return nil }
        let video = selectedEmbeddedVideo
        let audio = audioTracks.first { $0.id == selectedAudioID }
        return ClipExportSource(media: media, duration: duration, videoStream: video?.streamIndex,
                                audioStream: audio?.streamIndex ?? (audio?.externalFile != nil ? 0 : nil),
                                audioFile: audio?.externalFile.map { URL(fileURLWithPath: $0) })
    }
    package func markClipStart() {
        guard canExportClip, position < duration else { return }
        if showClipExport { adjustClipEdge(.start, to: position); return }
        clipStart = max(0, position)
        if let end = clipEnd, end <= position { clipEnd = nil }
        showIndicator(symbol: "scissors", text: "Clip start · \(clockTime(position))")
    }
    package func markClipEnd() {
        if showClipExport { adjustClipEdge(.end, to: position); return }
        guard canExportClip, position > (clipStart ?? 0) else {
            showIndicator(symbol: "scissors", text: "Choose an end after the clip start"); return
        }
        clipEnd = min(position, duration)
        if clipStart == nil { clipStart = 0 }
        showIndicator(symbol: "scissors", text: "Clip end · \(clockTime(position))")
    }
    package func openClipExport() {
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
    package var showShortcuts = false
    package var isPictureInPicture = false { didSet { updateSubtitlePosition() } }
    package var onTogglePictureInPicture: (() -> Void)?
    package var selectedEmbeddedVideo: MediaTrack? { tracks.first { $0.kind == "video" && $0.selected && $0.externalFile == nil } }
    package var timelineVideoStream: Int? {
        guard let video = selectedEmbeddedVideo, !video.isAlbumArt else { return nil }
        return video.streamIndex
    }
    package var canPictureInPicture: Bool { media != nil && tracks.contains(where: { $0.kind == "video" }) }
    package var search = "" { didSet { filterTranscript() } }
    package var notice: String?
    package var transcriptStatus = "Choose a subtitle track or open a subtitle file."
    package var hasFirstAnchor = false
    package var isSeeking = false { didSet { updateSamplingTimer() } }
    package var dropTargeted = false
    package var isFullscreen = false {
        didSet {
            if !isFullscreen { fullscreenHUD.setVisible(false, animated: false) }
            updateSubtitlePosition()
        }
    }
    package let fullscreenHUD = HUDVisibility(scheduler: nil)
    package var fullscreenControlsVisible = false {
        didSet { fullscreenHUD.setVisible(fullscreenControlsVisible, animated: isFullscreen) }
    }
    package var fullscreenVideoHeight: CGFloat = 0 { didSet { updateSubtitlePosition() } }
    package var fullscreenHUDHeight: CGFloat = 0 { didSet { updateSubtitlePosition() } }
    private var pictureInPictureVideoHeight: CGFloat = 0
    private var pictureInPictureHUDHeight: CGFloat = 0
    private var appliedSubtitlePosition: Double?
    private var appliedASSOverride: String?
    package var fullscreenControlsHovered = false
    package var fullscreenPopoverOpen = false
    package private(set) var indicator: PlaybackIndicator?

    private func showIndicator(symbol: String, text: String, progress: Double? = nil, chapterName: String? = nil) {
        indicatorTimer?.cancel()
        indicator = PlaybackIndicator(symbol: symbol, text: text, progress: progress, chapterName: chapterName)
        indicatorTimer = scheduler.schedule(after: 1.5) { [weak self] in self?.indicator = nil }
    }

    package var subtitleTracks: [MediaTrack] { tracks.filter { $0.kind == "sub" } }
    package var audioTracks: [MediaTrack] { tracks.filter { $0.kind == "audio" } }
    package var selectedTrack: MediaTrack? { subtitleTracks.first { $0.id == selectedSubtitleID } }
    package var selectedCue: SubtitleCue? { cues.first { $0.id == selectedCueID } }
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

    /// `historyFile` overrides the environment's history location; tests pass one to stay isolated.
    package init(environment: PlatformEnvironment, settings: PlaybackSettings, engine: PlaybackEngine,
                 metadataEnabled: Bool = true, historyFile: URL? = nil) {
        self.environment = environment
        self.settings = settings
        self.engine = engine
        self.metadataEnabled = metadataEnabled
        clipExporter = ClipExportController(environment: environment)
        store = RecordStore(directory: environment.storage.playbackRecords, attribute: environment.storage.playbackAttribute)
        introStore = IntroStore(directory: environment.storage.introCache)
        wasOnACPower = environment.powerSource.isOnACPower
        // Automated playback fixtures must not appear in the user's recent files.
        historyStore = metadataEnabled || historyFile != nil
            ? PlaybackHistoryStore(file: historyFile ?? environment.storage.historyFile) : nil
        for visibility in [episodePanelVisibility, subtitlePanelVisibility, visualSubtitlePanelVisibility, clipPanelVisibility, fullscreenHUD] {
            visibility.attach(scheduler: environment.scheduler)
        }
        fullscreenHUD.onChange = { [weak self] _ in self?.updateSubtitlePosition() }
        revealFolder = { [environment] folder in environment.revealer.openFolder(folder) }
        changeHistory { try $0.load() }
        applyRenderingQuality()
        if settings.rememberVolume {
            let savedVolume = settings.storedVolume
            lastUnmutedVolume = settings.unmutedVolume; volume = savedVolume
        }
        engine.set("volume", "\(volume)")
        applySubtitleAppearance()
        let coalescer = Coalescer<Void>(scheduler: environment.scheduler, delay: 0.05) { [weak self] in
            self?.applySubtitleAppearance()
            self?.applyRenderingQuality()
        }
        settingsCoalescer = coalescer
        settingsSubscription = settings.changed.subscribe { [weak self] in
            // Quality applies at once; macOS may report before the value is stored, so it
            // also reports again afterward. Subtitle styling waits for a burst to settle.
            self?.applyRenderingQuality()
            coalescer.submit(())
        }
        environment.powerSource.onChange = { [weak self] in self?.powerSourceChanged() }
        engine.onRendererReady = { [weak self] in self?.loadPendingMedia() }
        engine.onFileLoaded = { [weak self] in self?.fileLoaded() }
        engine.onTracksChanged = { [weak self] in self?.refreshTracks() }
        engine.onPlaybackStateChanged = { [weak self] in self?.sample() }
        engine.onEnd = { [weak self] ended, error in
            guard let self, self.media != nil else { return }
            if ended && !self.isSeeking && self.seekTracker.target == nil { self.finishPlayback() }
            if let error { self.loaded = false; self.notice = "Could not play this file: \(error)" }
        }
        fileManagerProgress.onError = { [weak self] in self?.notice = $0 }
        fileManagerProgress.onErrorResolved = { [weak self] message in
            if self?.notice == message { self?.notice = nil }
        }
        fileManagerProgress.onEnabled = { [weak self] tags, comments in
            guard let self, self.loaded, let media = self.media else { return }
            if tags { self.fileManagerProgress.markOpened(media) }
            if comments { self.fileManagerProgress.saveProgress(media: media, position: self.position, duration: self.duration) }
        }
        updateSamplingTimer()
    }

    /// True while a loaded, unpaused file shows video: the display must stay awake.
    package private(set) var isPlayingVideo = false
    @ObservationIgnored package let playbackActivityChanged = Signal()

    private func updatePlaybackActivity() {
        let playing = loaded && !paused && tracks.contains { $0.kind == "video" }
        guard playing != isPlayingVideo else { return }
        isPlayingVideo = playing
        environment.displaySleep.setInhibited(playing)
        playbackActivityChanged.send()
    }

    deinit { settingsSubscription?.cancel() }

    private func applyRenderingQuality() {
        let quality = environment.softwareRendering
            ? .efficient : settings.videoRenderingQuality.resolved(isOnACPower: powerSource.isOnACPower)
        guard quality != appliedRenderingQuality else { return }
        appliedRenderingQuality = quality
        engine.applyRenderingQuality(quality)
    }

    private func powerSourceChanged() {
        let connected = powerSource.isOnACPower
        guard connected != wasOnACPower else { return }
        wasOnACPower = connected
        applyRenderingQuality()
        guard loaded, settings.videoRenderingQuality == .automatic, !environment.softwareRendering else { return }
        let quality: VideoRenderingQuality = connected ? .highQuality : .efficient
        showIndicator(symbol: connected ? "powerplug.fill" : "leaf.fill", text: quality.title)
    }

    package func openPanel(subtitles: Bool = false) {
        environment.filePicker.pickMedia(title: subtitles ? "Open subtitles" : "Open media",
                                         extensions: subtitles ? Self.subtitleExtensions : Self.mediaExtensions) { [weak self] url in
            if let url { self?.open(url) }
        }
    }

    package static let subtitleExtensions = ["srt", "vtt", "ass", "ssa", "sub"]
    package static let mediaExtensions = FolderQueue.mediaExtensions

    private func changeHistory(_ change: (PlaybackHistoryStore) throws -> Void) {
        guard let historyStore else { return }
        do { try change(historyStore) }
        catch { notice = "Playback history could not be saved or loaded: \(error.localizedDescription)" }
        history = historyStore.entries
    }

    package func openHistory(_ entry: PlaybackHistoryEntry) {
        guard entry.isAvailable else { notice = "This file is unavailable. Reconnect its drive or open it from its new location."; return }
        open(entry.url)
    }

    /// The file before or after the current one: by TVmaze's episode order when
    /// that is turned on and known, otherwise by name.
    package func adjacentFile(_ direction: Int, in queue: FolderQueue? = nil) -> URL? {
        guard let queue = queue ?? folderQueue else { return nil }
        return adjacentFile(direction, in: queue, order: episodeOrder)
    }

    private func adjacentFile(_ direction: Int, in queue: FolderQueue, order: TVmazeEpisodeOrder?) -> URL? {
        let current = queue.files[queue.currentIndex]
        if usesEpisodeOrder, let order, order.folder == current.deletingLastPathComponent().standardizedFileURL {
            switch order.catalog.navigate(from: current, in: queue.files, direction: direction, showTitle: order.title) {
            case .file(let url): return url
            case .none: return nil
            case .unavailable: break
            }
        }
        return queue.adjacent(direction)
    }

    private static func episodeOrder(for url: URL, options: TVmazeOptions) async -> TVmazeEpisodeOrder? {
        guard let query = TVmazeQuery(media: url),
              let found = try? await TVmazeService.shared.catalog(for: query, options: options),
              !found.catalog.isEmpty else { return nil }
        return TVmazeEpisodeOrder(folder: url.deletingLastPathComponent().standardizedFileURL, title: query.title, catalog: found.catalog)
    }

    /// Fetch the episode list in the background so Next never waits on the network.
    private var usesEpisodeOrder: Bool { capabilities.episodeOrdering && settings.tvmazeEpisodeOrder }

    private func prepareEpisodeOrder(for url: URL) {
        guard usesEpisodeOrder else { return }
        let folder = url.deletingLastPathComponent().standardizedFileURL
        guard episodeOrder?.folder != folder else { return }
        episodeOrder = nil
        // The service runs on its own actor; publish its result on the main loop.
        let options = settings.tvmazeOptions, scheduler = self.scheduler
        Task { [weak self] in
            guard let order = await Self.episodeOrder(for: url, options: options) else { return }
            scheduler.perform { [weak self] in
                guard let self, self.media?.deletingLastPathComponent().standardizedFileURL == folder else { return }
                self.episodeOrder = order
            }
        }
    }

    package func continueWatching(_ folder: PlaybackHistoryFolder) {
        let entry = folder.lastPlayed
        guard entry.isFinished else { openHistory(entry); return }
        guard usesEpisodeOrder else { openNext(after: entry, in: folder.id, order: nil); return }
        // Opening the file updates the views, so it resumes on the main loop.
        let options = settings.tvmazeOptions, scheduler = self.scheduler
        Task { [weak self] in
            let order = await Self.episodeOrder(for: entry.url, options: options)
            scheduler.perform { [weak self] in self?.openNext(after: entry, in: folder.id, order: order) }
        }
    }

    private func openNext(after entry: PlaybackHistoryEntry, in folder: URL, order: TVmazeEpisodeOrder?) {
        do {
            let queue = try FolderQueue(current: entry.url)
            guard let next = adjacentFile(1, in: queue, order: order) else {
                notice = "There is no next media file in \(folder.lastPathComponent)."
                return
            }
            open(next)
        } catch { notice = "Could not read this folder: \(error.localizedDescription)" }
    }

    package func removeHistory(_ entry: PlaybackHistoryEntry) { changeHistory { try $0.remove(entry.id) } }
    package func removeHistoryFolder(_ folder: URL) { changeHistory { try $0.removeFolder(folder) } }
    /// Replaceable so tests can observe the request without opening a window.
    @ObservationIgnored package var revealFolder: (URL) -> Bool = { _ in false }
    package func clearHistory() { changeHistory { try $0.clear() } }

    package func showHistory() {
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
        indicatorTimer?.cancel(); indicator = nil
        position = 0; duration = 0; paused = true; isSeeking = false
        tracks = []; cues = []; selectedCueID = nil; selectedAudioID = 0; selectedSubtitleID = 0
        chapters = []; folderQueue = nil; showSubtitles = false; showVisualSubtitleSync = false
        showEpisodes = false; episodeLoadID = UUID(); episodeRecords = [:]; episodesLoading = false
        sync = SubtitleSync(); audioDelay = 0; resetAnchor()
        // History belongs to the player, even when a sheet or Settings has focus.
        environment.windowTitle.setTitle("Player")
        changeHistory { try $0.load() }
    }

    package func navigateFolder(_ direction: Int) {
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
    package func open(_ url: URL, at start: Double? = nil) {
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
        indicatorTimer?.cancel(); indicator = nil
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
        environment.windowTitle.setTitle(url.deletingPathExtension().lastPathComponent)
    }

    private func loadPendingMedia() {
        guard engine.rendererReady, let pendingMedia else { return }
        self.pendingMedia = nil
        // Let Matroska's cue index find subtitles that started well before the opening position.
        // The separate lookback for files without indexed cue durations stays bounded.
        let start = pendingStart ?? record.resumePosition
        engine.set("demuxer-mkv-subtitle-preroll-secs-index", "\(max(10, start))")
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
        let start = pendingStart ?? (record.resumePosition > 0 ? record.resumePosition : nil)
        pendingStart = nil
        for path in record.externalSubtitles where FileManager.default.isReadableFile(atPath: path) {
            engine.command(["sub-add", path, "auto"])
        }
        tracks = engine.tracks().map(MediaTrack.init)
        let preferences = settings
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
        // mpv can only recover overlapping cues for a track selected when the seek runs.
        if let start { seek(start, showFeedback: false) }
        if metadataEnabled && capabilities.fileManagerProgress { fileManagerProgress.markOpened(media) }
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

    package func refreshTracks() {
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
    package func addSubtitle(_ url: URL) -> Bool {
        guard loaded else { notice = "Open a video before adding subtitles."; return false }
        let result = engine.command(["sub-add", url.path, "select"])
        guard result >= 0 else { notice = "Could not load these subtitles."; return false }
        if !record.externalSubtitles.contains(url.path) { record.externalSubtitles.append(url.path) }
        showSubtitles = true
        refreshTracks()
        if let selectedTrack, settings.rememberTrackChoices {
            settings.trackPreferences.rememberSubtitles(selectedTrack)
        }
        save()
        return true
    }

    package func chooseSubtitle(_ id: Int, showFeedback: Bool = true, rememberChoice: Bool = true) {
        guard loaded, id == 0 || subtitleTracks.contains(where: { $0.id == id }) else { return }
        engine.set("sid", id == 0 ? "no" : "\(id)")
        activateSubtitle(id)
        if rememberChoice, settings.rememberTrackChoices {
            settings.trackPreferences.rememberSubtitles(selectedTrack)
        }
        if showFeedback {
            let label: String
            if let index = subtitleTracks.firstIndex(where: { $0.id == id }) {
                label = "Subtitles \(index + 1)/\(subtitleTracks.count) · \(subtitleTracks[index].title)"
            } else { label = "Subtitles off" }
            showIndicator(symbol: "captions.bubble", text: label)
        }
    }
    package func cycleSubtitle() {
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
    package func chooseAudio(_ id: Int, showFeedback: Bool = true, rememberChoice: Bool = true) {
        guard loaded, audioTracks.contains(where: { $0.id == id }) else { return }
        engine.set("aid", "\(id)"); activateAudio(id)
        if rememberChoice, let track = audioTracks.first(where: { $0.id == id }), settings.rememberTrackChoices {
            settings.trackPreferences.rememberAudio(track)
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
        if capabilities.introDetection { detectIntro(); detectOutro() }
    }
    package func nudgeAudio(_ amount: Double) { setAudioDelay(((audioDelay + amount) * 10).rounded() / 10) }
    package func resetAudioSync() { setAudioDelay(0) }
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
    package func cycleAudio() {
        guard loaded else { return }
        guard !audioTracks.isEmpty else {
            showIndicator(symbol: "waveform", text: "No audio tracks"); return
        }
        let index = audioTracks.firstIndex(where: { $0.id == selectedAudioID }) ?? -1
        chooseAudio(audioTracks[(index + 1) % audioTracks.count].id)
    }

    package func toggleMute() { volume = volume == 0 ? lastUnmutedVolume : 0 }

    private func finishPlayback() {
        guard loaded, !handledEOF else { return }
        handledEOF = true; position = duration; paused = true
        engine.set("pause", "yes"); save()
        if showClipExport { stopClipPreview(); return }
        let behavior = settings.nextFileBehavior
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

    package func respondToNextFile(_ prompt: NextFilePrompt, loadNext: Bool, remember: Bool) {
        guard nextFilePrompt?.id == prompt.id, media == prompt.current, handledEOF else { return }
        nextFilePrompt = nil
        if remember { settings.nextFileBehavior = loadNext ? .always : .history }
        if loadNext { open(prompt.next) }
        else { showHistory() }
    }
    package func stepFrame(backward: Bool) {
        guard loaded, !isSeeking else { return }
        seekTracker = SeekTracker()
        engine.set("pause", "yes"); paused = true
        frameStepOrigin = position
        frameStepDeadline = ProcessInfo.processInfo.systemUptime + 3
        updateSamplingTimer()
        engine.command([backward ? "frame-back-step" : "frame-step"])
    }
    package func navigateChapter(_ direction: Int) {
        guard !chapters.isEmpty else { return }
        let target = direction > 0 ? chapters.first(where: { $0.time > position + 0.1 })
            : chapters.last(where: { $0.time < position - 1 })
        if let target { seek(target.time); save() }
    }

    /// Whole seconds, plus tenths when another bookmark shares the second.
    package func bookmarkClock(_ time: Double) -> String {
        guard bookmarkList.needsFraction(time) else { return clockTime(time) }
        return clockTime(time) + ".\(Int((time * 10).rounded(.down)) % 10)"
    }
    package func bookmarkTitle(_ bookmark: Bookmark) -> String {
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
    package func addBookmark(at requested: Double? = nil, label: String? = nil) {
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
    package func removeBookmark(at requested: Double? = nil) {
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

    package func removeAllBookmarks() {
        guard loaded, !bookmarkList.isEmpty else { return }
        removedBookmarks = bookmarkList.removeAll()
        commitBookmarks()
        showIndicator(symbol: "bookmark.slash", text: removedBookmarks.count == 1 ? "Removed 1 bookmark" : "Removed \(removedBookmarks.count) bookmarks")
    }

    package func restoreRemovedBookmarks() {
        guard loaded, !removedBookmarks.isEmpty else { return }
        let count = removedBookmarks.count
        bookmarkList.restore(removedBookmarks)
        removedBookmarks = []
        commitBookmarks()
        showIndicator(symbol: "bookmark.fill", text: count == 1 ? "Restored 1 bookmark" : "Restored \(count) bookmarks")
    }

    package func beginEditingBookmark(at time: Double) {
        guard loaded, !showBookmarkTime, let bookmark = bookmarkList.nearest(to: time, within: BookmarkList.tolerance) else { return }
        editingBookmark = bookmark
        showBookmarkTime = true
    }

    /// Applies the edit sheet. An empty label clears it.
    package func editBookmark(_ original: Bookmark, time: Double, label: String?) {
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

    package func jumpToBookmark(_ time: Double) {
        guard loaded, let bookmark = bookmarkList.nearest(to: time, within: BookmarkList.tolerance) else { return }
        seek(bookmark.time, showFeedback: false); visitedBookmark = bookmark.time; save()
        showIndicator(symbol: "bookmark.fill", text: "Bookmark \(bookmarkClock(bookmark.time))",
                      progress: duration > 0 ? bookmark.time / duration : 0, chapterName: bookmark.label)
    }

    package func navigateBookmark(_ direction: Int) {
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
    package var bookmarkClipRange: (start: Double, end: Double)? {
        guard canExportClip, let pair = bookmarkList.surrounding(seekTracker.target ?? position) else { return nil }
        return (pair.start.time, pair.end.time)
    }
    package func clipBetweenBookmarks() {
        guard !showClipExport, !clipExporter.running, let range = bookmarkClipRange else { return }
        clipStart = range.start; clipEnd = range.end
        openClipExport()
    }
    package func applySubtitleAppearance() {
        let p = settings
        engine.set("sub-font", p.subtitleFont.isEmpty ? "sans-serif" : p.subtitleFont)
        engine.set("sub-font-size", "\(p.subtitleSize)")
        // Outline and background boxes need mpv 0.38 or later.
        if capabilities.subtitleStyling {
            engine.set("sub-outline-size", "\(p.subtitleOutline)")
            engine.set("sub-border-style", p.subtitleBackground > 0 ? "background-box" : "outline-and-shadow")
            engine.set("sub-back-color", "0.0/0.0/0.0/\(p.subtitleBackground)")
        }
        updateSubtitlePosition()
    }

    package func setPictureInPictureSubtitleClearance(height: CGFloat, visibility: Double, controlsHeight: CGFloat) {
        pictureInPictureVideoHeight = height
        pictureInPictureHUDHeight = visibility * (controlsHeight + 8)
        updateSubtitlePosition()
    }

    private func updateSubtitlePosition() {
        let preferences = settings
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

    package func togglePause() {
        guard loaded else { return }
        if isPreviewingClip { stopClipPreview(); return }
        if engine.flag("eof-reached") { seek(0, showFeedback: false) }
        paused = !engine.flag("pause"); engine.set("pause", paused ? "yes" : "no")
        if paused { sample(); save() }
        showIndicator(symbol: paused ? "pause.fill" : "play.fill", text: paused ? "Paused" : "Playing")
    }
    package func seek(_ seconds: Double, showFeedback: Bool = true, forward: Bool? = nil) {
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
    package func skip(_ seconds: Double) {
        guard seconds != 0 else { return }
        seek((seekTracker.target ?? position) + seconds, forward: seconds > 0)
    }

    package func setScrubbing(_ editing: Bool) {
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

    package func scrub(to seconds: Double) {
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
        else { scrubTimer = scheduler.schedule(after: delay) { [weak self] in self?.previewScrub() } }
    }

    private func previewScrub() {
        let target = scrubTarget
        cancelScrubPreview()
        guard isSeeking, let target else { return }
        seek(target, showFeedback: false)
        lastScrubSeekTime = ProcessInfo.processInfo.systemUptime
    }

    private func cancelScrubPreview() {
        scrubTimer?.cancel(); scrubTimer = nil; scrubTarget = nil
    }

    package func nudge(_ amount: Double) {
        guard selectedTrack != nil else { return }
        sync.offset += amount; resetAnchor(); saveSync()
        showIndicator(symbol: "captions.bubble", text: String(format: "Subtitles %+.2f s", sync.offset))
    }
    package func resetSync() { sync = SubtitleSync(); resetAnchor(); saveSync() }
    package func applyVisualSubtitleSync(_ value: SubtitleSync) {
        guard selectedTrack != nil, value.offset.isFinite, value.rate.isFinite, (0.1...10).contains(value.rate), value != sync else { return }
        visualSyncUndo = (sync, value, mediaSession, selectedSubtitleID)
        sync = value; resetAnchor(); saveSync()
    }
    package func undoVisualSubtitleSync() {
        guard canUndoVisualSubtitleSync, let undo = visualSyncUndo else { return }
        sync = undo.before; visualSyncUndo = nil; resetAnchor(); saveSync()
    }
    package func matchSelected(secondPoint: Bool = false) {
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

    package private(set) var exportingSubtitles = false
    package var canExportStyledSubtitles: Bool {
        guard let track = selectedTrack else { return false }
        return ["ass", "ssa"].contains(track.codec.lowercased())
            || track.externalFile.map { ["ass", "ssa"].contains(URL(fileURLWithPath: $0).pathExtension.lowercased()) } == true
    }
    package func exportSubtitles(preserveStyles: Bool = false) {
        guard !exportingSubtitles, let media, let track = selectedTrack,
              preserveStyles ? canExportStyledSubtitles : !cues.isEmpty else { return }
        let correction = sync
        let originalSSA = track.externalFile.map { URL(fileURLWithPath: $0).pathExtension.lowercased() == "ssa" } == true
        let ext = preserveStyles ? (originalSSA ? "ssa" : "ass") : "srt"
        let plainContents = preserveStyles ? "" : Subtitles.exportSRT(cues, sync: correction)
        let scheduler = self.scheduler
        environment.filePicker.pickSaveLocation(suggestedName: "\(media.deletingPathExtension().lastPathComponent).synced.\(ext)",
                                                extensions: [ext]) { [weak self] url in
            guard let url, let self else { return }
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
                scheduler.perform { [weak self] in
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
        // MicroDVD stores frame numbers. FFmpeg honors the file's declared rate first,
        // and uses subfps for headerless files just as mpv uses the video's rate.
        let inputOptions: [String]
        if track.externalFile != nil, track.codec == "microdvd" {
            // mpv uses 25 fps when there is no selected video stream.
            let fps = tracks.contains { $0.kind == "video" && $0.selected }
                ? engine.number("current-tracks/video/demux-fps") ?? engine.number("container-fps") ?? 0 : 25
            inputOptions = fps.isFinite && fps > 0 ? ["-subfps", "\(fps)"] : []
        } else { inputOptions = [] }
        let process = Process(); extraction = process
        let extracts = capabilities.transcriptExtraction, scheduler = self.scheduler
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            var parsed: [SubtitleCue] = []
            if track.externalFile != nil, ["srt", "vtt"].contains(input.pathExtension.lowercased()),
               let data = try? Data(contentsOf: input), let text = Subtitles.decode(data) { parsed = Subtitles.parse(text) }
            else if extracts {
                let executable = ExternalTool.path("ffmpeg")
                if let executable {
                    let temporary = FileManager.default.temporaryDirectory.appendingPathComponent("player-\(generation).srt")
                    defer { try? FileManager.default.removeItem(at: temporary) }
                    process.executableURL = URL(fileURLWithPath: executable)
                    process.arguments = ["-nostdin", "-v", "error"] + inputOptions + ["-i", input.path, "-map",
                        track.externalFile == nil ? "0:\(track.streamIndex ?? 0)" : "0:s:0", "-c:s", "srt", "-y", temporary.path]
                    process.standardOutput = FileHandle.nullDevice; process.standardError = FileHandle.nullDevice
                    do {
                        try process.run(); process.waitUntilExit()
                        if process.terminationStatus == 0, let text = try? String(contentsOf: temporary) { parsed = Subtitles.parse(text) }
                    } catch { /* Nudging remains available when text extraction is unavailable. */ }
                }
            }
            let result = parsed
            let styledSource = styled && extracts ? try? SubtitleFileExport.styledSource(media: media, track: track) : nil
            scheduler.perform {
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
        guard needed else { timer?.cancel(); timer = nil; return }
        guard timer == nil else { return }
        timer = scheduler.repeating(every: 0.2, tolerance: 0.02) { [weak self] in self?.sample() }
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
        if !finished && !showClipExport && capabilities.introDetection { autoSkipDetectedSegment() }
        if (!wasPaused && paused) || (paused && completedDiscontinuity)
            || (!paused && Date().timeIntervalSince(lastSave) >= 15) { save() }
    }
    private func cancelExtraction() {
        if let extraction, extraction.isRunning { extraction.terminate() }
        extraction = nil
    }
    package func save() {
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
        if metadataEnabled && capabilities.fileManagerProgress { fileManagerProgress.saveProgress(media: media, position: position, duration: duration) }
        let chapterTitle = chapters.last { $0.time <= record.position }?.title
        changeHistory { try $0.updateProgress(for: media, position: record.position, duration: duration > 0 ? duration : record.duration, chapterTitle: chapterTitle) }
        lastSave = Date()
    }
    package func shutdown(completion: @escaping () -> Void) {
        stopClipPreview()
        segmentAnalyses.values.forEach { $0.cancel() }
        sample(); save(); shuttingDown = true; timer?.cancel(); timer = nil; indicatorTimer?.cancel(); cancelExtraction()
        removeRenderedSubtitle()
        nextFilePrompt = nil
        cancelScrubPreview()
        clipExporter.shutdown { [self] in fileManagerProgress.flush(completion: completion) }
    }

    private func resetIntro() {
        segmentAnalyses.values.forEach { $0.cancel() }; episodeSegments = [:]
        automaticallySkipped = []
    }
    package func detectIntro(reset: Bool = false) { detectSegment(.intro, reset: reset) }
    package func detectOutro(reset: Bool = false) { detectSegment(.outro, reset: reset) }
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
            self.episodeSegments[kind] = SegmentState(interval: result.skipInterval)
        }
    }
    package func skipCurrentSegment() {
        guard let kind = skippableSegment else { return }
        skipSegment(kind)
    }
    package func skipSegment(_ kind: EpisodeSegmentKind) {
        guard canSkipSegment(kind), let interval = playbackSegment(kind) else { return }
        automaticallySkipped.insert(kind)
        seek(interval.end); save()
        showIndicator(symbol: "forward.end.fill", text: "\(kind.title) skipped")
    }
    private func autoSkipDetectedSegment() {
        guard loaded, !paused, !isSeeking, seekTracker.target == nil, !engine.playbackState.seeking else { return }
        let preferences = settings
        for kind in EpisodeSegmentKind.allCases {
            let enabled = kind == .intro ? preferences.autoSkipIntros : preferences.autoSkipOutros
            guard enabled, !automaticallySkipped.contains(kind), canSkipSegment(kind) else { continue }
            skipSegment(kind)
            return
        }
    }
    package func dismissIntro() { dismissSegment(.intro) }
    package func dismissOutro() { dismissSegment(.outro) }
    package func dismissSegment(_ kind: EpisodeSegmentKind) {
        guard let media, let identity = IntroMediaIdentity(url: media) else { return }
        do { try introStore.saveOverride(.init(interval: nil, source: .dismissed), for: identity, kind: kind) }
        catch { return }
        segmentAnalyses[kind]?.cancel(); episodeSegments[kind] = SegmentState(dismissed: true)
    }

}

// MARK: - Observed state

extension PlayerModel {
    /// Every observed stored property, private ones included, so a probe can watch all of them.
    /// Battery checks rely on it to catch any property that starts changing during playback;
    /// a unit test compares it against the model's stored properties.
    package static let observedProperties: [(name: String, keyPath: PartialKeyPath<PlayerModel>)] = [
        ("record", \PlayerModel.record),
        ("loaded", \PlayerModel.loaded),
        ("handledEOF", \PlayerModel.handledEOF),
        ("nextFilePrompt", \PlayerModel.nextFilePrompt),
        ("lastUnmutedVolume", \PlayerModel.lastUnmutedVolume),
        ("chapters", \PlayerModel.chapters),
        ("bookmarkList", \PlayerModel.bookmarkList),
        ("removedBookmarks", \PlayerModel.removedBookmarks),
        ("visitedBookmark", \PlayerModel.visitedBookmark),
        ("pendingStart", \PlayerModel.pendingStart),
        ("automaticallySkipped", \PlayerModel.automaticallySkipped),
        ("episodeSegments", \PlayerModel.episodeSegments),
        ("smokeTestSegments", \PlayerModel.smokeTestSegments),
        ("pendingMedia", \PlayerModel.pendingMedia),
        ("seekTracker", \PlayerModel.seekTracker),
        ("scrubTarget", \PlayerModel.scrubTarget),
        ("lastScrubSeekTime", \PlayerModel.lastScrubSeekTime),
        ("scrubForward", \PlayerModel.scrubForward),
        ("resumeAfterScrub", \PlayerModel.resumeAfterScrub),
        ("shuttingDown", \PlayerModel.shuttingDown),
        ("frameStepOrigin", \PlayerModel.frameStepOrigin),
        ("frameStepDeadline", \PlayerModel.frameStepDeadline),
        ("sampleCount", \PlayerModel.sampleCount),
        ("saveCount", \PlayerModel.saveCount),
        ("lastSave", \PlayerModel.lastSave),
        ("transcriptGeneration", \PlayerModel.transcriptGeneration),
        ("styledTranscript", \PlayerModel.styledTranscript),
        ("renderedSubtitle", \PlayerModel.renderedSubtitle),
        ("firstAnchor", \PlayerModel.firstAnchor),
        ("media", \PlayerModel.media),
        ("history", \PlayerModel.history),
        ("folderQueue", \PlayerModel.folderQueue),
        ("episodeOrder", \PlayerModel.episodeOrder),
        ("showEpisodes", \PlayerModel.showEpisodes),
        ("episodeRecords", \PlayerModel.episodeRecords),
        ("episodesLoading", \PlayerModel.episodesLoading),
        ("episodesError", \PlayerModel.episodesError),
        ("episodeLoadID", \PlayerModel.episodeLoadID),
        ("duration", \PlayerModel.duration),
        ("paused", \PlayerModel.paused),
        ("volume", \PlayerModel.volume),
        ("tracks", \PlayerModel.tracks),
        ("selectedSubtitleID", \PlayerModel.selectedSubtitleID),
        ("selectedAudioID", \PlayerModel.selectedAudioID),
        ("audioDelay", \PlayerModel.audioDelay),
        ("cues", \PlayerModel.cues),
        ("filteredCues", \PlayerModel.filteredCues),
        ("transcriptRows", \PlayerModel.transcriptRows),
        ("activeCueIDs", \PlayerModel.activeCueIDs),
        ("currentCueID", \PlayerModel.currentCueID),
        ("cueText", \PlayerModel.cueText),
        ("cueIndex", \PlayerModel.cueIndex),
        ("cueIndexDirty", \PlayerModel.cueIndexDirty),
        ("transcriptFocusUpdateCount", \PlayerModel.transcriptFocusUpdateCount),
        ("selectedCueID", \PlayerModel.selectedCueID),
        ("sync", \PlayerModel.sync),
        ("showSubtitles", \PlayerModel.showSubtitles),
        ("showVisualSubtitleSync", \PlayerModel.showVisualSubtitleSync),
        ("visualSyncUndo", \PlayerModel.visualSyncUndo),
        ("showOnlineSubtitles", \PlayerModel.showOnlineSubtitles),
        ("onOpenOpenSubtitlesSettings", \PlayerModel.onOpenOpenSubtitlesSettings),
        ("mediaSession", \PlayerModel.mediaSession),
        ("showJumpToTime", \PlayerModel.showJumpToTime),
        ("showBookmarkTime", \PlayerModel.showBookmarkTime),
        ("editingBookmark", \PlayerModel.editingBookmark),
        ("showClipExport", \PlayerModel.showClipExport),
        ("isPreviewingClip", \PlayerModel.isPreviewingClip),
        ("clipStart", \PlayerModel.clipStart),
        ("clipEnd", \PlayerModel.clipEnd),
        ("showShortcuts", \PlayerModel.showShortcuts),
        ("isPictureInPicture", \PlayerModel.isPictureInPicture),
        ("onTogglePictureInPicture", \PlayerModel.onTogglePictureInPicture),
        ("search", \PlayerModel.search),
        ("notice", \PlayerModel.notice),
        ("transcriptStatus", \PlayerModel.transcriptStatus),
        ("hasFirstAnchor", \PlayerModel.hasFirstAnchor),
        ("isSeeking", \PlayerModel.isSeeking),
        ("dropTargeted", \PlayerModel.dropTargeted),
        ("isFullscreen", \PlayerModel.isFullscreen),
        ("fullscreenControlsVisible", \PlayerModel.fullscreenControlsVisible),
        ("fullscreenVideoHeight", \PlayerModel.fullscreenVideoHeight),
        ("fullscreenHUDHeight", \PlayerModel.fullscreenHUDHeight),
        ("pictureInPictureVideoHeight", \PlayerModel.pictureInPictureVideoHeight),
        ("pictureInPictureHUDHeight", \PlayerModel.pictureInPictureHUDHeight),
        ("appliedSubtitlePosition", \PlayerModel.appliedSubtitlePosition),
        ("appliedASSOverride", \PlayerModel.appliedASSOverride),
        ("fullscreenControlsHovered", \PlayerModel.fullscreenControlsHovered),
        ("fullscreenPopoverOpen", \PlayerModel.fullscreenPopoverOpen),
        ("indicator", \PlayerModel.indicator),
        ("isPlayingVideo", \PlayerModel.isPlayingVideo),
        ("exportingSubtitles", \PlayerModel.exportingSubtitles)
    ]

    /// Reads every observed property, registering each with any surrounding observation tracking.
    package func readObservedState() {
        for property in Self.observedProperties { _ = self[keyPath: property.keyPath] }
    }
}
