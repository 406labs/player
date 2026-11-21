import AppKit
import Combine
import PlayerCore

final class ClipExportController: ObservableObject {
    @Published var startText = "0"
    @Published var endText = "0"
    @Published var name = "Clip"
    @Published var mode: ClipExportMode = .joined
    @Published var subtitleID = 0
    @Published private(set) var subtitleTracks: [MediaTrack] = []
    private var subtitleTiming: [String: SubtitleSync] = [:]
    @Published private(set) var source: ClipExportSource?
    @Published private(set) var audioTitle = "No audio track"
    @Published private(set) var running = false
    @Published private(set) var cancelling = false
    @Published private(set) var progress = 0.0
    @Published private(set) var error: String?
    @Published private(set) var outputs: [URL] = []
    @Published var viewport: ClosedRange<Double> = 0...1
    private var job: ClipExportJob?
    private var shutdownCompletion: (() -> Void)?

    static func time(_ seconds: Double) -> String {
        ClipSelection.timestamp(seconds)
    }

    var selection: ClipSelection? {
        guard let source, let start = PlaybackNavigation.time(startText), let end = PlaybackNavigation.time(endText) else { return nil }
        return ClipSelection(start: start, end: end, duration: source.duration)
    }
    func setSelection(_ selection: ClipSelection) {
        guard !running, outputs.isEmpty else { return }
        startText = Self.time(selection.start); endText = Self.time(selection.end)
    }
    func fitSelection() { if let selection { viewport = selection.viewport() } }
    func showEntireVideo() { if let source { viewport = 0...source.duration } }
    func zoom(_ factor: Double) {
        guard let selection else { return }
        viewport = selection.viewport(span: (viewport.upperBound - viewport.lowerBound) * factor,
                                      center: (viewport.lowerBound + viewport.upperBound) / 2)
    }
    func pan(to fraction: Double) {
        guard let source, let selection else { return }
        let span = viewport.upperBound - viewport.lowerBound
        viewport = selection.viewport(span: span, center: max(0, min(1, fraction)) * (source.duration - span) + span / 2)
    }
    func pan(by seconds: Double) {
        guard let selection else { return }
        viewport = selection.viewport(span: viewport.upperBound - viewport.lowerBound,
                                      center: (viewport.lowerBound + viewport.upperBound) / 2 + seconds)
    }
    func zoom(delta: Double, anchor: Double) {
        guard let source, let selection else { return }
        let fraction = min(1, max(0, anchor)), span = viewport.upperBound - viewport.lowerBound
        let time = viewport.lowerBound + span * fraction
        let nextSpan = min(source.duration, max(1, span * exp(-min(80, max(-80, delta)) * 0.012)))
        viewport = selection.viewport(span: nextSpan, center: time + nextSpan * (0.5 - fraction))
    }

    func prepare(source: ClipExportSource, audioTitle: String?, start: Double?, end: Double?, position: Double,
                 subtitleTracks: [MediaTrack] = [], selectedSubtitleID: Int = 0, subtitleTiming: [String: SubtitleSync] = [:]) {
        guard !running else { return }
        self.source = source; self.audioTitle = audioTitle ?? "No audio track"
        self.subtitleTracks = subtitleTracks; self.subtitleTiming = subtitleTiming
        subtitleID = subtitleTracks.first(where: { $0.id == selectedSubtitleID && canExportSubtitle($0) })?.id ?? 0
        let lower = start ?? min(max(0, position), max(0, source.duration - 1))
        startText = Self.time(lower)
        endText = Self.time(end ?? min(source.duration, lower + 30))
        name = String(source.media.deletingPathExtension().lastPathComponent.prefix(40))
            .replacingOccurrences(of: ":", with: "-") + " clip"
        if name.hasPrefix(".") { name = "Clip " + name }
        mode = source.modes.first ?? .audio
        outputs = []; error = nil; progress = 0
        fitSelection()
    }

    func canExportSubtitle(_ track: MediaTrack) -> Bool {
        ClipExportSubtitle.supports(codec: subtitleCodec(track)) && (track.externalFile != nil || track.streamIndex != nil)
    }
    private func subtitleCodec(_ track: MediaTrack) -> String {
        if !track.codec.isEmpty { return track.codec }
        return track.externalFile.map { URL(fileURLWithPath: $0).pathExtension } ?? ""
    }

    func request(directory: URL) throws -> ClipExportRequest {
        guard let source, let start = PlaybackNavigation.time(startText), let end = PlaybackNavigation.time(endText) else {
            throw ClipExportError.invalid("Enter start and end times as seconds, mm:ss, or hh:mm:ss.")
        }
        var subtitle: ClipExportSubtitle?
        if subtitleID != 0 {
            guard let track = subtitleTracks.first(where: { $0.id == subtitleID }), canExportSubtitle(track) else {
                throw ClipExportError.invalid("Choose an available text subtitle track or No subtitles.")
            }
            subtitle = ClipExportSubtitle(file: track.externalFile.map { URL(fileURLWithPath: $0) } ?? source.media,
                                          stream: track.externalFile == nil ? track.streamIndex : nil,
                                          codec: subtitleCodec(track), sync: subtitleTiming[track.key] ?? SubtitleSync())
        }
        return try ClipExportRequest(source: source, start: start, end: end, mode: mode, directory: directory, name: name, subtitle: subtitle)
    }

    var rangeDuration: Double? {
        guard let start = PlaybackNavigation.time(startText), let end = PlaybackNavigation.time(endText),
              let source, start < end, end <= source.duration else { return nil }
        return end - start
    }

    func chooseDestination() {
        guard !running else { return }
        do { _ = try request(directory: FileManager.default.temporaryDirectory) }
        catch { self.error = error.localizedDescription; return }
        let panel = NSOpenPanel()
        panel.title = "Choose a folder for the clip"
        panel.prompt = "Export here"
        panel.canChooseFiles = false; panel.canChooseDirectories = true
        panel.canCreateDirectories = true; panel.allowsMultipleSelection = false
        let complete: (NSApplication.ModalResponse) -> Void = { [weak self] response in
            guard response == .OK, let folder = panel.url else { return }
            self?.start(directory: folder)
        }
        if let window = NSApp.keyWindow { panel.beginSheetModal(for: window, completionHandler: complete) }
        else { panel.begin(completionHandler: complete) }
    }

    func start(directory: URL) {
        guard !running else { return }
        do {
            let request = try request(directory: directory)
            let job = ClipExportJob(request: request)
            self.job = job; running = true; cancelling = false; progress = 0; error = nil; outputs = []
            job.start(progress: { [weak self] value in
                DispatchQueue.main.async { if self?.running == true { self?.progress = value } }
            }, completion: { [weak self] result in
                DispatchQueue.main.async {
                    guard let self else { return }
                    self.running = false; self.cancelling = false; self.job = nil
                    switch result {
                    case .success(let files): self.outputs = files; self.progress = 1
                    case .failure(let error): self.error = error.localizedDescription
                    }
                    let completion = self.shutdownCompletion; self.shutdownCompletion = nil; completion?()
                }
            })
        } catch { self.error = error.localizedDescription }
    }

    func cancel() { guard running else { return }; cancelling = true; job?.cancel() }
    func shutdown(completion: @escaping () -> Void) {
        guard running else { completion(); return }
        shutdownCompletion = completion; cancel()
    }
    func reveal() { if !outputs.isEmpty { NSWorkspace.shared.activateFileViewerSelecting(outputs) } }
    func clearResult() { guard !running else { return }; outputs = []; error = nil }
}
