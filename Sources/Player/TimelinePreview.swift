import AppKit

struct TimelinePreviewFrame {
    let image: NSImage?
    let approximate: Bool
    let isFinal: Bool
}

struct TimelinePreviewSource {
    let media: URL
    let stream: String
    let cacheID: String

    init(_ media: URL, streamIndex: Int? = nil) {
        self.media = media
        stream = streamIndex.map { "0:\($0)" } ?? "0:v:0"
        let values = try? media.resourceValues(forKeys: [.contentModificationDateKey, .fileSizeKey])
        cacheID = "\(media.path):\(values?.contentModificationDate?.timeIntervalSince1970 ?? 0):\(values?.fileSize ?? 0):\(stream)"
    }
}

/// Progressive frames with one decoder at a time and a bounded, memory-only cache.
// The lock protects generation and process ownership. NSCache is thread-safe.
final class TimelinePreviewProvider: @unchecked Sendable {
    private let queue = DispatchQueue(label: "player.timeline-preview", qos: .utility)
    private let lock = NSLock()
    private var generation = 0
    private var process: Process?
    private let cache = NSCache<NSString, NSImage>()
    init() { cache.countLimit = 160; cache.totalCostLimit = 16 * 1024 * 1024 }

    // History only needs one still per visible card. Serialize these requests
    // separately from the interactive timeline and keep decoded frames bounded.
    private static let historyQueue = DispatchQueue(label: "player.history-stills", qos: .utility)
    private static let historyCache: NSCache<NSString, NSImage> = {
        let cache = NSCache<NSString, NSImage>()
        cache.countLimit = 32
        cache.totalCostLimit = 12 * 1024 * 1024
        return cache
    }()

    static func historyStill(media: URL, time: Double) async -> NSImage? {
        let decoder = TimelinePreviewProvider()
        return await withTaskCancellationHandler {
            await withCheckedContinuation { continuation in
                historyQueue.async {
                    guard decoder.valid(0), FileManager.default.isReadableFile(atPath: media.path) else {
                        continuation.resume(returning: nil)
                        return
                    }
                    let source = TimelinePreviewSource(media)
                    let key = decoder.key(source, time: floor(time), draft: false)
                    if let image = historyCache.object(forKey: key) {
                        continuation.resume(returning: image)
                        return
                    }
                    let image = decoder.decode(source: source, time: floor(time), draft: false, token: 0)
                    if let image { historyCache.setObject(image, forKey: key, cost: 448 * 300 * 4) }
                    continuation.resume(returning: image)
                }
            }
        } onCancel: { decoder.cancel() }
    }

    func cancel() {
        lock.lock(); generation += 1
        if let process, process.isRunning { process.terminate() }
        lock.unlock()
    }
    private func valid(_ token: Int) -> Bool {
        lock.lock(); defer { lock.unlock() }; return token == generation
    }
    static func sampleTime(_ time: Double, duration: Double?) -> Double {
        let last = duration.map { max(0, $0 - 0.001) } ?? time
        return floor((max(0, min(time, last)) * 1000).nextUp) / 1000
    }
    private func key(_ source: TimelinePreviewSource, time: Double, draft: Bool) -> NSString {
        "\(source.cacheID):\(draft ? "draft" : "sharp"):\(draft ? floor(time / 2) * 2 : time)" as NSString
    }
    func cached(source: TimelinePreviewSource, time: Double) -> TimelinePreviewFrame? {
        guard time.isFinite else { return nil }
        if let image = cache.object(forKey: key(source, time: time, draft: false)) {
            return .init(image: image, approximate: false, isFinal: true)
        }
        if let image = cache.object(forKey: key(source, time: time, draft: true)) {
            return .init(image: image, approximate: true, isFinal: false)
        }
        return nil
    }
    // Compatibility for callers that only need the final frame.
    func request(media: URL, time: Double, completion: @escaping (NSImage?) -> Void) {
        requestProgressive(source: TimelinePreviewSource(media), time: time) { if $0.isFinal { completion($0.image) } }
    }
    func requestProgressive(source: TimelinePreviewSource, time: Double, duration: Double? = nil, draftOnly: Bool = false, update: @escaping (TimelinePreviewFrame) -> Void) {
        cancel()
        guard time.isFinite else { update(.init(image: nil, approximate: false, isFinal: true)); return }
        let time = Self.sampleTime(time, duration: duration)
        lock.lock(); let token = generation; lock.unlock()
        if let hit = cached(source: source, time: time) {
            if draftOnly { update(.init(image: hit.image, approximate: hit.approximate, isFinal: true)); return }
            update(hit)
            if hit.isFinal { prefetch(source: source, time: time, duration: duration, token: token); return }
        }
        queue.async { [weak self] in
            guard let self, self.valid(token) else { return }
            let draftKey = self.key(source, time: time, draft: true)
            var draft = self.cache.object(forKey: draftKey)
            if draft == nil {
                draft = self.decode(source: source, time: floor(time / 2) * 2, draft: true, token: token)
                if let draft, self.valid(token) {
                    self.cache.setObject(draft, forKey: draftKey, cost: 160 * 108 * 4)
                    if !draftOnly { self.deliver(.init(image: draft, approximate: true, isFinal: false), token: token, update: update) }
                }
            }
            guard self.valid(token) else { return }
            if draftOnly {
                self.deliver(.init(image: draft, approximate: true, isFinal: true), token: token, update: update)
                return
            }
            let sharp = self.decode(source: source, time: time, draft: false, token: token)
            guard self.valid(token) else { return }
            if let sharp { self.cache.setObject(sharp, forKey: self.key(source, time: time, draft: false), cost: 448 * 300 * 4) }
            self.deliver(.init(image: sharp ?? draft, approximate: sharp == nil && draft != nil, isFinal: true), token: token, update: update)
            if sharp != nil || draft != nil { self.prefetch(source: source, time: time, duration: duration, token: token) }
        }
    }
    /// Warm the first hover area when media becomes ready, without scanning the whole video.
    func prepare(source: TimelinePreviewSource, time: Double, duration: Double) {
        cancel()
        guard time.isFinite, duration.isFinite, duration > 0 else { return }
        lock.lock(); let token = generation; lock.unlock()
        prefetch(source: source, time: max(0, time), duration: duration, token: token, includeCenter: true)
    }
    private func prefetch(source: TimelinePreviewSource, time: Double, duration: Double?, token: Int, includeCenter: Bool = false) {
        queue.asyncAfter(deadline: .now() + 0.15) { [weak self] in
            guard let self else { return }
            for offset in includeCenter ? [0.0, 2, -2] : [2.0, -2] {
                guard self.valid(token) else { return }
                let target = floor((time + offset) / 2) * 2
                guard target >= 0, duration.map({ target < $0 }) ?? true else { continue }
                let key = self.key(source, time: target, draft: true)
                guard self.cache.object(forKey: key) == nil else { continue }
                if let image = self.decode(source: source, time: target, draft: true, token: token), self.valid(token) {
                    self.cache.setObject(image, forKey: key, cost: 160 * 108 * 4)
                }
            }
        }
    }
    private func deliver(_ frame: TimelinePreviewFrame, token: Int, update: @escaping (TimelinePreviewFrame) -> Void) {
        DispatchQueue.main.async { [weak self] in
            guard self?.valid(token) == true else { return }
            update(frame)
        }
    }
    private func decode(source: TimelinePreviewSource, time: Double, draft: Bool, token: Int) -> NSImage? {
        guard valid(token), let executable = ["/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg"].first(where: { FileManager.default.isExecutableFile(atPath: $0) }) else { return nil }
        let job = Process()
        let file = FileManager.default.temporaryDirectory.appendingPathComponent("player-thumbnail-\(UUID().uuidString).jpg")
        defer { try? FileManager.default.removeItem(at: file) }
        job.executableURL = URL(fileURLWithPath: executable)
        // Drafts seek directly to a nearby keyframe, avoiding decoding the intervening frames.
        // Preserve frames before the target. At output time zero, fps selects the frame
        // covering the requested millisecond even when the next frame starts a new scene.
        // A container can round its last packet's end down. Hold that last picture
        // for one extra frame so a seek to the displayed endpoint can still sample it.
        let sampling = draft ? "" : "tpad=stop_mode=clone:stop=1,fps=1000:start_time=0:round=up:eof_action=pass,"
        job.arguments = ["-nostdin", "-v", "error", "-threads", "1", "-noaccurate_seek"]
            + (draft ? ["-skip_frame", "nokey"] : [])
            + ["-ss", String(time), "-i", source.media.path, "-map", source.stream, "-frames:v", "1",
               "-vf", "\(sampling)scale=\(draft ? "160:108" : "448:300"):force_original_aspect_ratio=decrease",
               "-fps_mode", "passthrough", "-q:v", draft ? "8" : "5", "-y", file.path]
        job.standardOutput = FileHandle.nullDevice; job.standardError = FileHandle.nullDevice
        lock.lock()
        guard token == generation else { lock.unlock(); return nil }
        process = job
        do { try job.run() } catch { process = nil; lock.unlock(); return nil }
        lock.unlock()
        let timeout = DispatchWorkItem { [weak self, weak job] in
            guard let self, let job else { return }
            self.lock.lock(); defer { self.lock.unlock() }
            if self.process === job, job.isRunning { job.terminate() }
        }
        DispatchQueue.global().asyncAfter(deadline: .now() + 4, execute: timeout)
        job.waitUntilExit(); timeout.cancel()
        lock.lock(); let current = token == generation; process = nil; lock.unlock()
        guard current, job.terminationStatus == 0, let data = try? Data(contentsOf: file) else { return nil }
        // Own the data before deleting the temporary JPEG.
        return NSImage(data: data)
    }
    deinit { cancel() }
}

final class TimelinePreviewPanel: NSPanel {
    let imageView = NSImageView()
    let timestamp = NSTextField(labelWithString: "")
    let chapter = NSTextField(labelWithString: "")
    private let spinner = NSProgressIndicator()
    private let root = NSView()
    override var canBecomeKey: Bool { false }
    override var canBecomeMain: Bool { false }

    init() {
        super.init(contentRect: NSRect(x: 0, y: 0, width: 96, height: 32), styleMask: [.borderless, .nonactivatingPanel], backing: .buffered, defer: false)
        isReleasedWhenClosed = false; hasShadow = true; backgroundColor = .clear; isOpaque = false
        ignoresMouseEvents = true; hidesOnDeactivate = true
        root.wantsLayer = true
        root.layer?.backgroundColor = NSColor(calibratedWhite: 0.09, alpha: 0.98).cgColor
        root.layer?.cornerRadius = 8; root.layer?.masksToBounds = true
        root.layer?.borderColor = NSColor.white.withAlphaComponent(0.15).cgColor
        root.layer?.borderWidth = 1
        imageView.imageScaling = .scaleProportionallyUpOrDown
        timestamp.font = .monospacedDigitSystemFont(ofSize: 12, weight: .medium)
        timestamp.textColor = .white; timestamp.alignment = .center
        chapter.font = .systemFont(ofSize: 11)
        chapter.textColor = .lightGray; chapter.alignment = .center
        chapter.lineBreakMode = .byTruncatingTail
        spinner.style = .spinning; spinner.controlSize = .small; spinner.isDisplayedWhenStopped = false
        spinner.appearance = NSAppearance(named: .darkAqua)
        root.addSubview(imageView); root.addSubview(timestamp); root.addSubview(chapter); root.addSubview(spinner)
        contentView = root
        display(image: nil)
    }

    func display(image: NSImage?) {
        imageView.image = image
        layoutCard()
        setLoading(false)
    }

    func setCaption(_ text: String, chapter title: String?) {
        let title = title ?? ""
        guard timestamp.stringValue != text || chapter.stringValue != title else { return }
        timestamp.stringValue = text
        chapter.stringValue = title
        layoutCard()
    }

    private func layoutCard() {
        let image = imageView.image
        let chapterHeight: CGFloat = chapter.stringValue.isEmpty ? 0 : 16
        let width: CGFloat = image == nil && chapterHeight == 0 ? max(96, ceil(timestamp.intrinsicContentSize.width) + 48) : 208
        // Size the card to the actual frame, avoiding the large empty bands on widescreen films.
        let ratio = image.map { $0.size.width / max(1, $0.size.height) } ?? 1
        let height: CGFloat = image == nil ? 0 : min(150, 200 / ratio)
        let size = NSSize(width: width, height: height + chapterHeight + (image == nil ? 32 : 36))
        if root.frame.size != size { setContentSize(size) }
        imageView.frame = NSRect(x: 4, y: 32 + chapterHeight, width: width - 8, height: height)
        timestamp.frame = NSRect(x: 23, y: 7 + chapterHeight, width: width - 46, height: 18)
        chapter.isHidden = chapterHeight == 0
        chapter.frame = NSRect(x: 8, y: 5, width: width - 16, height: chapterHeight)
        spinner.frame = NSRect(x: width - 23, y: 8 + chapterHeight, width: 16, height: 16)
    }

    func setLoading(_ loading: Bool, dimImage: Bool = true) {
        // Keep the last image in place while decoding, but visibly mark it as pending.
        imageView.alphaValue = loading && dimImage ? 0.35 : 1
        if loading { spinner.startAnimation(nil) } else { spinner.stopAnimation(nil) }
    }
}
