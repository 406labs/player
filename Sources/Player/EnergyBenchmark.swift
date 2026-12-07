import AppKit
import MPVBridge
import OpenGL.GL3
import PlayerEngine
import PlayerPresentation

private var benchmarkFullscreen: FullscreenControls?

/// Opt-in, hidden measurement workload. Uses smoke-test storage and never exits
/// or changes the user's separately running Player instance.
func runEnergyBenchmark(model: PlayerModel, window: NSWindow) {
    func video(in view: NSView?) -> VideoView? {
        guard let view else { return nil }
        if let video = view as? VideoView { return video }
        return view.subviews.lazy.compactMap { video(in: $0) }.first
    }
    model.mpv.set("mute", "yes")
    Task { @MainActor in
        for _ in 0..<100 {
            if model.loaded { break }
            try? await Task.sleep(nanoseconds: 100_000_000)
        }
        guard model.loaded else { return }
        // Isolated experiments only: normal playback never reads these overrides.
        let environment = ProcessInfo.processInfo.environment
        if let raw = environment["PLAYER_ENERGY_QUALITY"], let quality = VideoRenderingQuality(rawValue: raw) {
            PlayerPreferences.shared.videoRenderingQuality = quality
        }
        if let encoded = environment["PLAYER_ENERGY_OPTIONS"],
           let data = encoded.data(using: .utf8),
           let options = try? JSONSerialization.jsonObject(with: data) as? [String: String] {
            for (key, value) in options { model.mpv.set(key, value) }
        }
        if environment["PLAYER_ENERGY_LARGE_SURFACE"] == "1" {
            window.setContentSize(NSSize(width: 1512, height: 949))
            window.contentView?.layoutSubtreeIfNeeded()
        }
        if let start = environment["PLAYER_ENERGY_START"], let seconds = Double(start) {
            model.seek(seconds, showFeedback: false)
        }
        model.showSubtitles = false
        model.showVisualSubtitleSync = false
        if CommandLine.arguments.contains("--energy-reopened") {
            model.showSubtitles = true
            model.showVisualSubtitleSync = true
            try? await Task.sleep(nanoseconds: 2_000_000_000)
            model.showSubtitles = false
            model.showVisualSubtitleSync = false
        }
        if CommandLine.arguments.contains("--energy-fullscreen") {
            benchmarkFullscreen = FullscreenControls(model: model, window: window,
                isActive: { true }, hideCursor: {}, showCursor: {})
            model.isFullscreen = true
        }
        if CommandLine.arguments.contains("--energy-paused"), !model.paused { model.togglePause() }
        try? await Task.sleep(nanoseconds: 4_000_000_000)
        if let directory = environment["PLAYER_ENERGY_CAPTURE_DIR"] {
            model.mpv.set("pause", "yes")
            for position in [35, 57, 75] {
                model.mpv.command(["seek", String(position), "absolute+exact"])
                try? await Task.sleep(nanoseconds: 800_000_000)
                // Read the actual scaled framebuffer. mpv's screenshot/perfdata
                // commands need advanced control, which this renderer does not use.
                if let view = video(in: window.contentView) {
                    view.openGLContext?.makeCurrentContext()
                    view.draw(view.bounds)
                    let pixels = view.convertToBacking(view.bounds)
                    let width = Int(pixels.width), height = Int(pixels.height)
                    var rgba = [UInt8](repeating: 0, count: width * height * 4)
                    glReadPixels(0, 0, GLsizei(width), GLsizei(height), GLenum(GL_RGBA), GLenum(GL_UNSIGNED_BYTE), &rgba)
                    if let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: width, pixelsHigh: height,
                        bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                        colorSpaceName: .deviceRGB, bytesPerRow: width * 4, bitsPerPixel: 32),
                       let destination = bitmap.bitmapData {
                        rgba.withUnsafeBytes { source in
                            for row in 0..<height {
                                destination.advanced(by: row * width * 4).update(from:
                                    source.baseAddress!.advanced(by: (height - row - 1) * width * 4).assumingMemoryBound(to: UInt8.self),
                                    count: width * 4)
                            }
                        }
                        if let data = bitmap.representation(using: .png, properties: [:]) {
                            try? data.write(to: URL(fileURLWithPath: "\(directory)/frame-\(position).png"))
                        }
                    }
                }
            }
            NSApp.terminate(nil)
            return
        }
        if let path = environment["PLAYER_ENERGY_PASSES"] {
            let metadata: [String: Any] = [
                "quality": PlayerPreferences.shared.videoRenderingQuality.rawValue,
                "isOnACPower": PowerSourceMonitor.readACPower(),
                "surface": video(in: window.contentView).map { NSStringFromRect($0.convertToBacking($0.bounds)) } ?? "unknown",
                "hwdec": model.mpv.string("hwdec-current") ?? "unknown",
                "options": Dictionary(uniqueKeysWithValues: ["scale", "cscale", "dscale", "sigmoid-upscaling", "linear-downscaling", "correct-downscaling"].map {
                    ($0, model.mpv.string($0) ?? "unknown")
                })
            ]
            if let data = try? JSONSerialization.data(withJSONObject: metadata, options: [.prettyPrinted, .sortedKeys]) {
                try? data.write(to: URL(fileURLWithPath: path))
            }
        }
        guard let path = ProcessInfo.processInfo.environment["PLAYER_ENERGY_READY"] else { return }
        try? Data("ready".utf8).write(to: URL(fileURLWithPath: path))
        if let statsPath = ProcessInfo.processInfo.environment["PLAYER_RENDER_STATS"] {
            while !Task.isCancelled {
                let stats = player_get_render_stats()
                var values = video(in: window.contentView)?.renderDiagnostics ?? [:]
                values.merge(["renders": Int(stats.renders), "newFrames": Int(stats.new_frames),
                    "redraws": Int(stats.redraws), "repeats": Int(stats.repeats),
                    "emptyFrames": Int(stats.empty_frames), "drawCalls": Int(stats.draw_calls),
                    "timerQueries": Int(stats.timer_queries)]) { _, new in new }
                values["uptimeNanoseconds"] = Int(ProcessInfo.processInfo.systemUptime * 1_000_000_000)
                values["droppedFrames"] = Int(model.mpv.number("frame-drop-count") ?? 0)
                values["decoderDroppedFrames"] = Int(model.mpv.number("decoder-frame-drop-count") ?? 0)
                if let data = try? JSONSerialization.data(withJSONObject: values) {
                    try? data.write(to: URL(fileURLWithPath: statsPath), options: .atomic)
                }
                try? await Task.sleep(nanoseconds: 1_000_000_000)
            }
        }
    }
}
