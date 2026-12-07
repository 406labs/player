import SwiftUI
import PlayerCore
import PlayerPresentation

/// The hidden test window has no accessibility tree. Noninteractive markers
/// give the test click coordinates from the current layout at either size.
private struct HistorySmokeMarker: NSViewRepresentable {
    let id: String
    final class Marker: NSView {
        override func hitTest(_ point: NSPoint) -> NSView? { nil }
    }
    func makeNSView(context: Context) -> Marker { Marker() }
    func updateNSView(_ view: Marker, context: Context) { view.identifier = .init(id) }
}

extension View {
    @ViewBuilder func historySmokeMarker(_ id: String) -> some View {
        if CommandLine.arguments.contains("--history-relaunch-test") || CommandLine.arguments.contains("--fullscreen-history-test") {
            background(HistorySmokeMarker(id: id).allowsHitTesting(false))
        } else { self }
    }
}

@MainActor
struct HistoryCardSmokeProbe {
    let window: NSWindow

    func find(_ id: String) -> NSView? {
        @MainActor func visit(_ view: NSView) -> NSView? {
            if view.identifier?.rawValue == id { return view }
            return view.subviews.lazy.compactMap(visit).first
        }
        return window.contentView.flatMap(visit)
    }

    func click(_ id: String) {
        guard let view = find(id) else { return }
        let point = view.convert(NSPoint(x: view.bounds.midX, y: view.bounds.midY), to: nil)
        guard let root = window.contentView, let target = root.hitTest(root.convert(point, from: nil)) else { return }
        for type: NSEvent.EventType in [.leftMouseDown, .leftMouseUp] {
            if let event = NSEvent.mouseEvent(with: type, location: point, modifierFlags: [],
                timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
                context: nil, eventNumber: 0, clickCount: 1, pressure: 1) {
                if type == .leftMouseDown { target.mouseDown(with: event) }
                else { target.mouseUp(with: event) }
            }
        }
    }
}

/// Exercise the real artwork view with an isolated preference domain and a
/// distinctive test image. No request leaves the headless test process.
@MainActor
func historyArtworkChecks(entry: PlaybackHistoryEntry) async -> [String: Bool] {
    let domain = SmokeDefaults.suite("history-artwork.\(UUID().uuidString)")
    let defaults = UserDefaults(suiteName: domain)!
    defer { defaults.removePersistentDomain(forName: domain) }
    let settings = PlayerPreferences(defaults: defaults)
    let swatch = NSImage(size: NSSize(width: 20, height: 30), flipped: false) { bounds in
        NSColor(srgbRed: 1, green: 0, blue: 1, alpha: 1).setFill()
        bounds.fill()
        NSColor(srgbRed: 0, green: 1, blue: 1, alpha: 1).setFill()
        bounds.insetBy(dx: 0, dy: 5).fill()
        return true
    }.tiffRepresentation
    var requests = 0
    var stillRequests = 0
    let view = NSHostingView(rootView: HistoryArtwork(entry: entry, preferences: settings, onlineThumbnail: { _ in
        requests += 1
        return swatch
    }, onlineStill: { _ in
        stillRequests += 1
        return swatch
    }).frame(width: 120, height: 80))
    let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 120, height: 80),
                          styleMask: .borderless, backing: .buffered, defer: false)
    window.contentView = view
    defer { window.contentView = nil }

    func showsSwatch() -> Bool {
        view.layoutSubtreeIfNeeded()
        guard let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) else { return false }
        view.cacheDisplay(in: view.bounds, to: bitmap)
        // A fill crop drops both magenta ends of this portrait in the wide test view.
        return [0.06, 0.5, 0.94].allSatisfy { fraction in
            guard let color = bitmap.colorAt(x: bitmap.pixelsWide / 2, y: Int(Double(bitmap.pixelsHigh) * fraction))?
                .usingColorSpace(.sRGB) else { return false }
            guard color.blueComponent > 0.8 else { return false }
            let greenMinusRed = color.greenComponent - color.redComponent
            return fraction == 0.5 ? greenMinusRed > 0.3 : greenMinusRed < -0.3
        }
    }
    /// A still fills the card, so only the cyan band of the swatch remains visible.
    func showsFilledSwatch() -> Bool {
        view.layoutSubtreeIfNeeded()
        guard let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) else { return false }
        view.cacheDisplay(in: view.bounds, to: bitmap)
        return [0.06, 0.5, 0.94].allSatisfy { fraction in
            guard let color = bitmap.colorAt(x: bitmap.pixelsWide / 2, y: Int(Double(bitmap.pixelsHigh) * fraction))?
                .usingColorSpace(.sRGB) else { return false }
            return color.blueComponent > 0.8 && color.greenComponent - color.redComponent > 0.3
        }
    }
    try? await Task.sleep(for: .milliseconds(200))
    let initiallyLocal = requests == 0 && !showsSwatch()
    settings.onlineHistoryThumbnails = true
    for _ in 0..<20 {
        try? await Task.sleep(for: .milliseconds(50))
        if showsSwatch() { break }
    }
    let online = requests == 1 && showsSwatch()
    if !online {
        print("History artwork probe: \(requests) lookup(s), \(swatch?.count ?? 0) image bytes, view \(view.bounds)")
        if let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
            view.cacheDisplay(in: view.bounds, to: bitmap)
            print("History artwork center pixel: \(String(describing: bitmap.colorAt(x: bitmap.pixelsWide / 2, y: bitmap.pixelsHigh / 2)?.usingColorSpace(.sRGB)))")
        }
    }
    settings.onlineHistoryThumbnails = false
    try? await Task.sleep(for: .milliseconds(200))
    let returnedToLocal = requests == 1 && !showsSwatch()
    // Episode stills are a separate opt-in and never look anything up while it is off.
    let stillsIdleByDefault = stillRequests == 0
    settings.tvmazeEpisodeStills = true
    for _ in 0..<20 {
        try? await Task.sleep(for: .milliseconds(50))
        if showsFilledSwatch() { break }
    }
    let stillShown = stillRequests == 1 && requests == 1 && showsFilledSwatch()
    settings.tvmazeEpisodeStills = false
    try? await Task.sleep(for: .milliseconds(200))
    return ["artworkSkipsLookupByDefault": initiallyLocal,
            "episodeStillsStayIdleUntilEnabled": stillsIdleByDefault,
            "episodeStillReplacesLocalFrame": stillShown,
            "episodeStillReturnsToLocalWhenDisabled": !showsFilledSwatch(),
            "artworkShowsEntireSeriesPoster": online,
            "artworkReturnsToLocalWhenDisabled": returnedToLocal]
}
