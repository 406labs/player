import AppKit
import Combine
import PlayerCore

/// Keep buffered audio visible while panning; coalesce requests outside the cache.
final class SubtitleWaveformProvider: ObservableObject {
    @Published private(set) var waveform: AudioWaveform?
    @Published private(set) var loading = false
    @Published private(set) var message: String?
    private let queue = DispatchQueue(label: "player.subtitle-waveform", qos: .userInitiated)
    private let lock = NSLock()
    private var generation = UUID()
    private var process: Process?
    private struct Buffer {
        let id = UUID()
        let waveform: AudioWaveform
        let lower: Double
        let upper: Double
        func contains(_ start: Double, _ end: Double) -> Bool { start >= lower && end <= upper }
    }
    private var context: String?
    private var buffers: [Buffer] = []
    private var displayedBuffer: UUID?
    private var pending: DispatchWorkItem?
    private var pendingRange: (lower: Double, upper: Double)?
    private(set) var decodeRequestCount = 0

    func cancel() {
        pending?.cancel(); pending = nil; pendingRange = nil
        lock.lock()
        generation = UUID()
        if let process, process.isRunning { process.terminate() }
        lock.unlock()
        loading = false
    }

    private func current(_ token: UUID) -> Bool {
        lock.lock(); defer { lock.unlock() }; return generation == token
    }

    func load(media: URL, track: MediaTrack?, start: Double, span: Double, audioDelay: Double, mediaSession: UUID? = nil) {
        guard let track else {
            cancel(); context = nil; buffers = []; displayedBuffer = nil; waveform = nil
            message = "Choose an audio track to show its waveform."; return
        }
        guard start.isFinite, span.isFinite, span > 0, audioDelay.isFinite else { return }
        let identity = "\(media.path):\(track.key):\(audioDelay):\(mediaSession?.uuidString ?? "")"
        if context != identity {
            cancel(); context = identity; buffers = []; displayedBuffer = nil; waveform = nil; message = nil
        }
        let margin = span * 0.25
        if let buffer = buffers.last(where: { $0.contains(start, start + span) }) {
            if displayedBuffer != buffer.id { waveform = buffer.waveform; displayedBuffer = buffer.id }
            message = nil
            if buffer.contains(max(0, start - margin), start + span + margin) {
                if pendingRange != nil { cancel() }
                return
            }
        }
        if let pendingRange, start >= pendingRange.lower, start + span <= pendingRange.upper { return }
        cancel(); message = nil
        guard let executable = ["/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg"].first(where: FileManager.default.isExecutableFile) else {
            message = "FFmpeg is required to show the audio waveform."; return
        }
        let source = track.externalFile.map { URL(fileURLWithPath: $0) } ?? media
        guard source.isFileURL else { message = "Waveforms require a local audio file."; return }
        guard let stream = track.streamIndex.map({ "0:\($0)" }) ?? (track.externalFile != nil ? "0:a:0" : nil) else {
            message = "The selected audio track cannot be decoded for a waveform."; return
        }
        // Decode ahead and behind the viewport. Quantizing the request avoids
        // replacing a job for tiny scroll deltas, even near a cache boundary.
        let sourceStart = floor(max(0, start - audioDelay - span) / 15) * 15
        let length = min(360, max(60, span * 3))
        let lower = sourceStart == 0 ? -Double.infinity : sourceStart + audioDelay
        let upper = sourceStart + audioDelay + length
        pendingRange = (lower, upper)
        lock.lock(); let token = generation; lock.unlock()
        loading = true
        let request = DispatchWorkItem { [weak self] in
            guard let self, self.current(token) else { return }
            self.pending = nil; self.decodeRequestCount += 1
            self.decode(source: source, executable: executable, stream: stream, sourceStart: sourceStart,
                        length: length, audioDelay: audioDelay, lower: lower, upper: upper, token: token)
        }
        pending = request
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.12, execute: request)
    }

    private func decode(source: URL, executable: String, stream: String, sourceStart: Double,
                        length: Double, audioDelay: Double, lower: Double, upper: Double, token: UUID) {
        queue.async { [weak self] in
            guard let self, self.current(token) else { return }
            let file = FileManager.default.temporaryDirectory.appendingPathComponent("player-waveform-\(UUID().uuidString).pcm")
            defer { try? FileManager.default.removeItem(at: file) }
            let job = Process()
            job.executableURL = URL(fileURLWithPath: executable)
            job.arguments = ["-nostdin", "-v", "error", "-threads", "1", "-ss", String(sourceStart), "-i", source.path,
                             "-t", String(length), "-map", stream, "-vn", "-ac", "1", "-ar", "8000", "-c:a", "pcm_s16le", "-f", "s16le", "-y", file.path]
            job.standardOutput = FileHandle.nullDevice; job.standardError = FileHandle.nullDevice
            self.lock.lock()
            guard self.generation == token else { self.lock.unlock(); return }
            self.process = job
            do { try job.run() }
            catch {
                self.process = nil; self.lock.unlock()
                self.deliver(nil, error: "Could not start waveform decoding.", token: token); return
            }
            self.lock.unlock()
            let timeout = DispatchWorkItem { [weak self, weak job] in
                guard let self, let job else { return }
                self.lock.lock(); defer { self.lock.unlock() }
                if self.process === job, job.isRunning { job.terminate() }
            }
            DispatchQueue.global().asyncAfter(deadline: .now() + 10, execute: timeout)
            job.waitUntilExit(); timeout.cancel()
            self.lock.lock(); if self.process === job { self.process = nil }; self.lock.unlock()
            guard self.current(token) else { return }
            if job.terminationStatus == 0, let data = try? Data(contentsOf: file), !data.isEmpty {
                let buffer = Buffer(waveform: AudioWaveform(pcm: data, start: sourceStart + audioDelay), lower: lower, upper: upper)
                self.deliver(buffer, error: nil, token: token)
            } else {
                self.deliver(nil, error: "No audio waveform in this range. Try another section or audio track.", token: token)
            }
        }
    }

    private func deliver(_ buffer: Buffer?, error: String?, token: UUID) {
        DispatchQueue.main.async { [weak self] in
            guard let self, self.current(token) else { return }
            if let buffer {
                self.buffers.append(buffer)
                if self.buffers.count > 4 { self.buffers.removeFirst() }
                self.waveform = buffer.waveform; self.displayedBuffer = buffer.id
            }
            self.pendingRange = nil; self.message = error; self.loading = false
        }
    }

    deinit { if let process, process.isRunning { process.terminate() } }
}
