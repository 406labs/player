import AppKit
import Combine
import PlayerCore
import PlayerPresentation

/// Publishes the shared waveform loader's state to SwiftUI.
final class SubtitleWaveformProvider: ObservableObject {
    @Published private(set) var waveform: AudioWaveform?
    @Published private(set) var loading = false
    @Published private(set) var message: String?
    private let loader = SubtitleWaveformLoader(scheduler: RunLoopScheduler.shared)
    var decodeRequestCount: Int { loader.decodeRequestCount }

    init() {
        loader.onChange = { [weak self] in
            guard let self else { return }
            self.waveform = self.loader.waveform
            self.loading = self.loader.loading
            self.message = self.loader.message
        }
    }

    func cancel() { loader.cancel() }

    func load(media: URL, track: MediaTrack?, start: Double, span: Double, audioDelay: Double, mediaSession: UUID? = nil) {
        loader.load(media: media, track: track, start: start, span: span, audioDelay: audioDelay, mediaSession: mediaSession)
    }
}
