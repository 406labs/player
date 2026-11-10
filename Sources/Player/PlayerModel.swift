import AppKit
import Combine
import PlayerCore
import UniformTypeIdentifiers

struct PlaybackIndicator {
    let symbol: String
    let text: String
    var progress: Double? = nil
}

final class PlayerModel: ObservableObject {
    let engine: MPVEngine
    private let store = RecordStore()
    private let historyStore: PlaybackHistoryStore?
    let finder = FinderTracking()
    private var record = PlaybackRecord()
    private var loaded = false
    private var pendingMedia: URL?
    private var seekTracker = SeekTracker()
    private var scrubTimer: Timer?
    private var scrubTarget: Double?
    private var lastScrubSeekTime: TimeInterval = -.infinity
    private var scrubForward = true
    private var resumeAfterScrub: Bool?
    private var timer: Timer?
    private var indicatorTimer: Timer?
    private var lastSave = Date()
    private var transcriptGeneration = UUID()
    private var extraction: Process?
    private var firstAnchor: (subtitle: Double, video: Double)?
    private let metadataEnabled: Bool

    @Published var media: URL?
    @Published private(set) var history: [PlaybackHistoryEntry] = []
    @Published private(set) var folderQueue: FolderQueue?
    @Published var position: Double = 0 { didSet { updateActiveCue() } }
    @Published var duration: Double = 0
    @Published var paused = true
    @Published var volume: Double = 80 {
        didSet {
            engine.set("volume", "\(volume)")
            if loaded, volume != oldValue {
                showIndicator(symbol: volume == 0 ? "speaker.slash.fill" : "speaker.wave.2.fill",
                              text: volume == 0 ? "Muted" : "Volume \(Int(volume.rounded()))%", progress: volume / 100)
            }
        }
    }
    @Published var tracks: [MediaTrack] = []
    @Published var selectedSubtitleID = 0
    @Published var selectedAudioID = 0
    @Published private(set) var audioDelay: Double = 0
    @Published var cues: [SubtitleCue] = [] { didSet { rebuildTranscript(); updateActiveCue() } }
    @Published private(set) var filteredCues: [SubtitleCue] = []
    @Published private(set) var transcriptRows: [SubtitleTranscriptRow] = []
    @Published private(set) var activeCueIDs: Set<Int> = []
    @Published private(set) var currentCueID: Int?
    private var cueText: [Int: String] = [:]
    @Published var selectedCueID: Int?
    @Published var sync = SubtitleSync() { didSet { rebuildTranscriptRows(); updateActiveCue() } }
    @Published var showSubtitles = false
    @Published var search = "" { didSet { filterTranscript() } }
    @Published var notice: String?
    @Published var transcriptStatus = "Choose a subtitle track or open a subtitle file."
    @Published var hasFirstAnchor = false
    @Published var isSeeking = false
    @Published var dropTargeted = false
    @Published var isFullscreen = false
    @Published private(set) var indicator: PlaybackIndicator?

    private func showIndicator(symbol: String, text: String, progress: Double? = nil) {
        indicatorTimer?.invalidate()
        indicator = PlaybackIndicator(symbol: symbol, text: text, progress: progress)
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
        let active = Subtitles.activeCueIDs(cues, at: position, sync: sync)
        if activeCueIDs != active { activeCueIDs = active }
        let current = cues.filter { active.contains($0.id) }.max { $0.start < $1.start }?.id
        if currentCueID != current { currentCueID = current }
    }

    init(metadataEnabled: Bool = true, historyFile: URL? = nil) throws {
        self.metadataEnabled = metadataEnabled
        // Automated playback fixtures must not appear in the user's recent files.
        historyStore = metadataEnabled || historyFile != nil ? PlaybackHistoryStore(file: historyFile) : nil
        engine = try MPVEngine()
        changeHistory { try $0.load() }
        engine.set("volume", "80")
        engine.onRendererReady = { [weak self] in self?.loadPendingMedia() }
        engine.onFileLoaded = { [weak self] in self?.fileLoaded() }
        engine.onTracksChanged = { [weak self] in self?.refreshTracks() }
        engine.onEnd = { [weak self] ended, error in
            guard let self, self.media != nil else { return }
            if ended && !self.isSeeking && self.seekTracker.target == nil { self.position = self.duration; self.paused = true; self.save() }
            if let error { self.loaded = false; self.notice = "Could not play this file: \(error)" }
        }
        finder.onError = { [weak self] in self?.notice = $0 }
        let timer = Timer(timeInterval: 0.2, repeats: true) { [weak self] _ in self?.sample() }
        self.timer = timer
        RunLoop.main.add(timer, forMode: .common)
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
    func removeHistory(_ entry: PlaybackHistoryEntry) { changeHistory { try $0.remove(entry.id) } }
    func clearHistory() { changeHistory { try $0.clear() } }

    func showHistory() {
        sample(); save()
        loaded = false; pendingMedia = nil; media = nil
        cancelScrubPreview()
        seekTracker = SeekTracker()
        resumeAfterScrub = nil
        engine.command(["stop"])
        transcriptGeneration = UUID(); cancelExtraction()
        indicatorTimer?.invalidate(); indicator = nil
        position = 0; duration = 0; paused = true; isSeeking = false
        tracks = []; cues = []; selectedCueID = nil; selectedAudioID = 0; selectedSubtitleID = 0
        folderQueue = nil; showSubtitles = false; sync = SubtitleSync(); audioDelay = 0; resetAnchor()
        if let window = NSApp.keyWindow {
            window.title = "Player"
            if window.styleMask.contains(.fullScreen) { window.toggleFullScreen(nil) }
        }
        changeHistory { try $0.load() }
    }

    func navigateFolder(_ direction: Int) {
        guard let media, direction == -1 || direction == 1 else { return }
        do {
            // Refresh to account for files added or removed since opening the folder.
            let queue = try FolderQueue(current: media)
            folderQueue = queue
            guard let next = queue.adjacent(direction) else {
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

    func open(_ url: URL) {
        guard url.isFileURL else { notice = "Player opens local files."; return }
        let url = url.standardizedFileURL
        if Self.subtitleExtensions.contains(url.pathExtension.lowercased()) { addSubtitle(url); return }
        guard Self.mediaExtensions.contains(url.pathExtension.lowercased()) else {
            notice = "Choose a local video or audio file."; return
        }
        guard FileManager.default.isReadableFile(atPath: url.path) else { notice = "This file is not readable."; return }
        sample(); save()
        indicatorTimer?.invalidate(); indicator = nil
        loaded = false; media = url; record = store.load(for: url)
        cancelScrubPreview()
        seekTracker = SeekTracker()
        resumeAfterScrub = nil
        position = 0; duration = 0; paused = false; isSeeking = false; cues = []; tracks = []; selectedSubtitleID = 0
        selectedAudioID = 0; audioDelay = 0
        folderQueue = try? FolderQueue(current: url)
        sync = SubtitleSync(); resetAnchor(); selectedCueID = nil; search = ""; notice = nil
        transcriptGeneration = UUID(); cancelExtraction()
        engine.set("sub-delay", "0"); engine.set("sub-speed", "1"); engine.set("sid", "auto")
        engine.set("audio-delay", "0"); engine.set("aid", "auto")
        engine.set("pause", "no")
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
        duration = engine.number("duration") ?? 0
        if record.resumePosition > 0 { seek(record.resumePosition, showFeedback: false) }
        for path in record.externalSubtitles where FileManager.default.isReadableFile(atPath: path) {
            engine.command(["sub-add", path, "auto"])
        }
        tracks = engine.tracks().map(MediaTrack.init)
        if record.subtitleKey == "off" { chooseSubtitle(0, showFeedback: false) }
        else if let saved = subtitleTracks.first(where: { $0.key == record.subtitleKey }) { chooseSubtitle(saved.id, showFeedback: false) }
        else { chooseSubtitle(subtitleTracks.first(where: \.selected)?.id ?? 0, showFeedback: false) }
        if let savedAudio = audioTracks.first(where: { $0.key == record.audioKey }) {
            chooseAudio(savedAudio.id, showFeedback: false)
        } else {
            activateAudio(audioTracks.first(where: \.selected)?.id ?? 0)
        }
        if metadataEnabled { finder.markOpened(media) }
        changeHistory { try $0.recordOpened(media, position: record.position, duration: duration > 0 ? duration : record.duration) }
        lastSave = Date()
    }

    func refreshTracks() {
        guard loaded else { return }
        tracks = engine.tracks().map(MediaTrack.init)
        let audio = audioTracks.first(where: \.selected)?.id ?? 0
        if audio != selectedAudioID { activateAudio(audio) }
        let selected = subtitleTracks.first(where: \.selected)?.id ?? 0
        if selected != selectedSubtitleID { activateSubtitle(selected) }
    }

    func addSubtitle(_ url: URL) {
        guard loaded else { notice = "Open a video before adding subtitles."; return }
        let result = engine.command(["sub-add", url.path, "select"])
        guard result >= 0 else { notice = "Could not load these subtitles."; return }
        if !record.externalSubtitles.contains(url.path) { record.externalSubtitles.append(url.path) }
        showSubtitles = true
        refreshTracks()
        save()
    }

    func chooseSubtitle(_ id: Int, showFeedback: Bool = true) {
        engine.set("sid", id == 0 ? "no" : "\(id)")
        activateSubtitle(id)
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
        selectedSubtitleID = id; selectedCueID = nil; resetAnchor()
        record.subtitleKey = selectedTrack?.key ?? "off"
        sync = selectedTrack.flatMap { record.syncByTrack[$0.key] } ?? SubtitleSync()
        applySync()
        loadTranscript()
        save()
    }
    func chooseAudio(_ id: Int, showFeedback: Bool = true) {
        guard loaded, audioTracks.contains(where: { $0.id == id }) else { return }
        engine.set("aid", "\(id)"); activateAudio(id)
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

    func togglePause() {
        guard loaded else { return }
        if engine.flag("eof-reached") { seek(0, showFeedback: false) }
        paused = !engine.flag("pause"); engine.set("pause", paused ? "yes" : "no")
        if paused { sample(); save() }
        showIndicator(symbol: paused ? "pause.fill" : "play.fill", text: paused ? "Paused" : "Playing")
    }
    func seek(_ seconds: Double, showFeedback: Bool = true, forward: Bool? = nil) {
        guard loaded, seconds.isFinite else { return }
        let target = max(0, min(duration, seconds))
        let forward = forward ?? (target >= (seekTracker.target ?? engine.number("time-pos") ?? position))
        if seekTracker.target != target {
            guard engine.command(["seek", "\(target)", "absolute+exact"]) >= 0 else { return }
            seekTracker.request(target, at: ProcessInfo.processInfo.systemUptime)
        }
        position = target
        if showFeedback {
            showIndicator(symbol: forward ? "forward.fill" : "backward.fill",
                          text: "\(clockTime(target)) / \(clockTime(duration))", progress: duration > 0 ? target / duration : 0)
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
    func matchSelected(secondPoint: Bool = false) {
        guard let cue = selectedCue else { return }
        let now = engine.number("time-pos") ?? position
        if secondPoint, let first = firstAnchor {
            guard let correction = SubtitleSync.matching(firstSubtitle: first.subtitle, firstVideo: first.video,
                secondSubtitle: cue.start, secondVideo: now) else {
                notice = "Choose a different line farther into the video, and pause at the moment it is spoken."; return
            }
            sync = correction
        } else {
            firstAnchor = (cue.start, now); hasFirstAnchor = true
            sync = .matching(subtitle: cue.start, video: now)
        }
        saveSync()
    }
    private func resetAnchor() { firstAnchor = nil; hasFirstAnchor = false }
    private func applySync() {
        engine.set("sub-delay", "\(sync.offset)"); engine.set("sub-speed", "\(sync.rate)")
    }
    private func saveSync() {
        guard let track = selectedTrack else { return }
        record.syncByTrack[track.key] = sync
        applySync(); save()
    }

    func exportSubtitles() {
        guard !cues.isEmpty else { return }
        let panel = NSSavePanel()
        panel.allowedContentTypes = [UTType(filenameExtension: "srt") ?? .plainText]
        panel.nameFieldStringValue = "\(media?.deletingPathExtension().lastPathComponent ?? "Subtitles").synced.srt"
        let contents = Subtitles.exportSRT(cues, sync: sync)
        panel.begin { [weak self] response in
            guard response == .OK, let url = panel.url else { return }
            do { try contents.write(to: url, atomically: true, encoding: .utf8) }
            catch { self?.notice = error.localizedDescription }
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
        let input = track.externalFile.map { URL(fileURLWithPath: $0) } ?? media
        let process = Process(); extraction = process
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            var parsed: [SubtitleCue] = []
            if track.externalFile != nil, ["srt", "vtt"].contains(input.pathExtension.lowercased()),
               let data = try? Data(contentsOf: input), let text = Subtitles.decode(data) { parsed = Subtitles.parse(text) }
            else {
                let executable = ["/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg"].first { FileManager.default.isExecutableFile(atPath: $0) }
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
            DispatchQueue.main.async {
                guard let self, self.transcriptGeneration == generation else { return }
                self.extraction = nil; self.cues = result
                self.transcriptStatus = result.isEmpty
                    ? "No readable text in this track. You can still adjust and save its timing below. Image subtitles cannot be exported as SRT."
                    : "\(result.count) lines"
            }
        }
    }

    private func sample() {
        guard loaded else { return }
        let nextPosition = seekTracker.sample(engine.number("time-pos") ?? position,
            seeking: engine.flag("seeking"), at: ProcessInfo.processInfo.systemUptime)
        if !isSeeking && position != nextPosition { position = nextPosition }
        let nextDuration = engine.number("duration") ?? duration
        if duration != nextDuration { duration = nextDuration }
        let wasPaused = paused, nextPaused = engine.flag("pause")
        if paused != nextPaused { paused = nextPaused }
        if !isSeeking && seekTracker.target == nil && engine.flag("eof-reached") && position != duration { position = duration }
        if (!wasPaused && paused) || Date().timeIntervalSince(lastSave) >= 15 { save() }
    }
    private func cancelExtraction() {
        if let extraction, extraction.isRunning { extraction.terminate() }
        extraction = nil
    }
    func save() {
        guard loaded, let media else { return }
        // Merely opening a file must not erase its previous progress.
        if WatchProgress.percent(position: position, duration: duration) != nil {
            record.position = position; record.duration = duration
        }
        do {
            _ = try store.save(record, for: media)
        } catch { notice = "Playback settings could not be saved: \(error.localizedDescription)" }
        if metadataEnabled { finder.saveProgress(media: media, position: position, duration: duration) }
        changeHistory { try $0.updateProgress(for: media, position: record.position, duration: duration > 0 ? duration : record.duration) }
        lastSave = Date()
    }
    func shutdown(completion: @escaping () -> Void) {
        sample(); save(); timer?.invalidate(); indicatorTimer?.invalidate(); cancelExtraction()
        cancelScrubPreview()
        finder.flush(completion: completion)
    }
}

func clockTime(_ seconds: Double) -> String {
    guard seconds.isFinite else { return "0:00" }
    let total = max(0, Int(seconds))
    return total >= 3600 ? String(format: "%d:%02d:%02d", total / 3600, total / 60 % 60, total % 60)
        : String(format: "%d:%02d", total / 60, total % 60)
}
