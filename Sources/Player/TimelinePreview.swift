import AppKit

/// One cancellable FFmpeg job at a time; cache is bounded and lives only in memory.
final class TimelinePreviewProvider {
    private let queue = DispatchQueue(label: "player.timeline-preview", qos: .utility)
    private let lock = NSLock()
    private var generation = 0
    private var process: Process?
    private let cache = NSCache<NSString, NSImage>()
    init() { cache.countLimit = 80; cache.totalCostLimit = 8 * 1024 * 1024 }

    func cancel() {
        lock.lock(); generation += 1
        if let process, process.isRunning { process.terminate() }
        lock.unlock()
    }
    func request(media: URL, time: Double, completion: @escaping (NSImage?) -> Void) {
        cancel()
        let bucket = floor(max(0, time))
        let modified = (try? media.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate)?.timeIntervalSince1970 ?? 0
        let key = "\(media.path):\(modified):\(bucket)" as NSString
        if let image = cache.object(forKey: key) { completion(image); return }
        lock.lock(); let token = generation; lock.unlock()
        queue.async { [weak self] in
            guard let self else { return }
            let job = Process()
            guard let executable = ["/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg"].first(where: { FileManager.default.isExecutableFile(atPath: $0) }) else {
                DispatchQueue.main.async { completion(nil) }; return
            }
            let file = FileManager.default.temporaryDirectory.appendingPathComponent("player-thumbnail-\(UUID().uuidString).jpg")
            defer { try? FileManager.default.removeItem(at: file) }
            job.executableURL = URL(fileURLWithPath: executable)
            job.arguments = ["-nostdin", "-v", "error", "-threads", "1", "-ss", String(bucket), "-i", media.path,
                             "-map", "0:v:0", "-frames:v", "1", "-vf", "scale=448:300:force_original_aspect_ratio=decrease", "-q:v", "5", "-y", file.path]
            job.standardOutput = FileHandle.nullDevice; job.standardError = FileHandle.nullDevice
            self.lock.lock()
            guard token == self.generation else { self.lock.unlock(); return }
            self.process = job
            do { try job.run() } catch { self.process = nil; self.lock.unlock(); DispatchQueue.main.async { completion(nil) }; return }
            self.lock.unlock()
            // Bound a damaged file/decoder stall as well as cancelling hover changes.
            let timeout = DispatchWorkItem { [weak self, weak job] in
                guard let self, let job else { return }
                self.lock.lock(); defer { self.lock.unlock() }
                if self.process === job, job.isRunning { job.terminate() }
            }
            DispatchQueue.global().asyncAfter(deadline: .now() + 4, execute: timeout)
            job.waitUntilExit(); timeout.cancel()
            self.lock.lock(); let valid = token == self.generation; self.process = nil; self.lock.unlock()
            guard valid else { return }
            let image = job.terminationStatus == 0 ? NSImage(contentsOf: file) : nil
            if let image { self.cache.setObject(image, forKey: key, cost: 448 * 300 * 4) }
            DispatchQueue.main.async { completion(image) }
        }
    }
    deinit { cancel() }
}

final class TimelinePreviewPanel: NSPanel {
    let imageView = NSImageView()
    let timestamp = NSTextField(labelWithString: "")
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
        spinner.style = .spinning; spinner.controlSize = .small; spinner.isDisplayedWhenStopped = false
        spinner.appearance = NSAppearance(named: .darkAqua)
        root.addSubview(imageView); root.addSubview(timestamp); root.addSubview(spinner)
        contentView = root
        display(image: nil)
    }

    func display(image: NSImage?) {
        imageView.image = image
        let width: CGFloat = image == nil ? 96 : 208
        // Size the card to the actual frame, avoiding the large empty bands on widescreen films.
        let ratio = image.map { $0.size.width / max(1, $0.size.height) } ?? 1
        let height: CGFloat = image == nil ? 0 : min(150, 200 / ratio)
        setContentSize(NSSize(width: width, height: height + (image == nil ? 32 : 36)))
        imageView.frame = NSRect(x: 4, y: 32, width: width - 8, height: height)
        timestamp.frame = NSRect(x: 8, y: 7, width: width - 16, height: 18)
        spinner.frame = NSRect(x: width - 23, y: 8, width: 16, height: 16)
        setLoading(false)
    }

    func setLoading(_ loading: Bool) {
        // Keep the last image in place while decoding, but visibly mark it as pending.
        imageView.alphaValue = loading ? 0.35 : 1
        if loading { spinner.startAnimation(nil) } else { spinner.stopAnimation(nil) }
    }
}
