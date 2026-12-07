import AppKit
import PlayerPresentation

@MainActor
func previewSampleColor(_ panel: TimelinePreviewPanel?) -> NSColor? {
    guard let data = panel?.imageView.image?.tiffRepresentation,
          let bitmap = NSBitmapImageRep(data: data) else { return nil }
    return bitmap.colorAt(x: bitmap.pixelsWide / 2, y: bitmap.pixelsHigh / 2)?.usingColorSpace(.deviceRGB)
}

@MainActor
func progressivePreviewChecks(media: URL) async -> (checks: [String: Bool], timings: [String: Double]) {
    let provider = TimelinePreviewProvider()
    let source = TimelinePreviewSource(media, streamIndex: 1)
    defer { provider.cancel() }
    var checks: [String: Bool] = [:]
    var timings: [String: Double] = [:]
    var frames: [TimelinePreviewFrame] = []
    let start = ProcessInfo.processInfo.systemUptime
    await withCheckedContinuation { (continuation: CheckedContinuation<Void, Never>) in
        provider.requestProgressive(source: source, time: 7, duration: 24) { frame in
            frames.append(frame)
            let elapsed = (ProcessInfo.processInfo.systemUptime - start) * 1000
            timings[frame.isFinal ? "sharpReadyMs" : "draftReadyMs"] = elapsed
            if frame.isFinal { continuation.resume() }
        }
    }
    checks["draftArrivesBeforeSharpFrame"] = frames.count == 2 && frames.first?.approximate == true && frames.first?.isFinal == false && frames.last?.approximate == false
    checks["progressiveFramesHaveDifferentResolutions"] = (frames.first?.image?.representations.first?.pixelsWide ?? 0) == 160
        && (frames.last?.image?.representations.first?.pixelsWide ?? 0) >= 400
    for (name, frame) in zip(["draft", "sharp"], frames) {
        if let data = frame.image?.tiffRepresentation, let bitmap = NSBitmapImageRep(data: data) {
            try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: "/tmp/player-preview-\(name).png"))
        }
    }
    let cachedStart = ProcessInfo.processInfo.systemUptime
    var synchronous = true, cacheDeliveredSynchronously = false
    provider.requestProgressive(source: source, time: 7, duration: 24) { frame in
        cacheDeliveredSynchronously = synchronous && frame.isFinal && frame.image != nil
    }
    synchronous = false
    timings["cachedFrameMs"] = (ProcessInfo.processInfo.systemUptime - cachedStart) * 1000
    checks["cachedSharpPreviewIsImmediate"] = cacheDeliveredSynchronously
    // The neighboring two-second bucket is prepared after the foreground request.
    for _ in 0..<60 {
        if provider.cached(source: source, time: 8)?.image != nil { break }
        try? await Task.sleep(nanoseconds: 50_000_000)
    }
    checks["neighborDraftPrepared"] = provider.cached(source: source, time: 8)?.approximate == true
    checks["streamCachesAreIsolated"] = provider.cached(source: TimelinePreviewSource(media, streamIndex: 0), time: 7) == nil
    var staleDelivered = false
    provider.requestProgressive(source: source, time: 15) { _ in staleDelivered = true }
    provider.cancel()
    try? await Task.sleep(nanoseconds: 200_000_000)
    checks["cancelSuppressesQueuedFrames"] = !staleDelivered
    let missing = TimelinePreviewSource(URL(fileURLWithPath: "/tmp/player-missing-preview-\(UUID().uuidString).mkv"))
    let failed: TimelinePreviewFrame = await withCheckedContinuation { continuation in
        provider.requestProgressive(source: missing, time: 1) { frame in
            if frame.isFinal { continuation.resume(returning: frame) }
        }
    }
    checks["missingMediaFinishesWithoutImage"] = failed.image == nil
    checks["mediaCacheDoesNotLeakAcrossFiles"] = provider.cached(source: missing, time: 7) == nil
    return (checks, timings)
}
