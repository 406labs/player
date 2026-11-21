import AppKit
import Combine

/// Reveals the fullscreen rail on pointer activity and balances cursor hiding.
final class FullscreenControls {
    private let model: PlayerModel
    private weak var window: NSWindow?
    private let now: () -> TimeInterval
    private let isActive: () -> Bool
    private let hideCursor: () -> Void
    private let showCursor: () -> Void
    private var timer: Timer?
    private var fullscreenSubscription: AnyCancellable?
    private var monitor: Any?
    private var observers: [NSObjectProtocol] = []
    private var lastActivity: TimeInterval
    private var wasActive = false
    private var menuTracking = false
    private(set) var cursorHidden = false

    init(model: PlayerModel, window: NSWindow, automatic: Bool = true,
         now: @escaping () -> TimeInterval = { ProcessInfo.processInfo.systemUptime },
         isActive: (() -> Bool)? = nil,
         hideCursor: @escaping () -> Void = { NSCursor.hide() },
         showCursor: @escaping () -> Void = { NSCursor.unhide() }) {
        self.model = model
        self.window = window
        self.now = now
        self.lastActivity = now()
        self.isActive = isActive ?? { [weak window] in
            guard let window, NSApp.isActive,
                  window.isKeyWindow || (window.isMainWindow && model.fullscreenPopoverOpen) else { return false }
            return model.fullscreenPopoverOpen || model.isSeeking
                || window.contentLayoutRect.contains(window.mouseLocationOutsideOfEventStream)
        }
        self.hideCursor = hideCursor
        self.showCursor = showCursor
        guard automatic else { return }
        monitor = NSEvent.addLocalMonitorForEvents(matching: [.mouseMoved, .leftMouseDragged, .rightMouseDragged,
            .otherMouseDragged, .leftMouseDown, .rightMouseDown, .leftMouseUp, .rightMouseUp, .scrollWheel]) { [weak self] event in
            if let self, event.window === self.window { self.pointerActivity() }
            return event
        }
        for (name, tracking) in [(NSMenu.didBeginTrackingNotification, true), (NSMenu.didEndTrackingNotification, false)] {
            observers.append(NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                self?.menuTracking = tracking
                self?.pointerActivity()
            })
        }
        fullscreenSubscription = model.$isFullscreen.removeDuplicates().sink { [weak self] fullscreen in
            self?.setPolling(fullscreen)
        }
    }

    private func setPolling(_ fullscreen: Bool) {
        timer?.invalidate(); timer = nil
        guard fullscreen else {
            wasActive = false
            setControlsVisible(false)
            setCursorHidden(false)
            return
        }
        let timer = Timer(timeInterval: 0.1, repeats: true) { [weak self] _ in self?.update() }
        timer.tolerance = 0.02
        self.timer = timer
        RunLoop.main.add(timer, forMode: .common)
    }

    var isPolling: Bool { timer != nil }

    func pointerActivity() {
        lastActivity = now()
        update(reveal: true)
    }

    func update(reveal: Bool = false) {
        guard model.isFullscreen, model.media != nil, isActive() else {
            wasActive = false
            setControlsVisible(false)
            setCursorHidden(false)
            return
        }
        if !wasActive { lastActivity = now() }
        wasActive = true
        let interacting = model.fullscreenControlsHovered || model.fullscreenPopoverOpen || model.isSeeking
            || model.showSubtitles || model.showEpisodes || model.showVisualSubtitleSync || model.showShortcuts || model.showJumpToTime || model.showBookmarkTime || model.showClipExport || window?.attachedSheet != nil || menuTracking
        if interacting || reveal {
            lastActivity = now()
            setControlsVisible(true)
        }
        let idle = now() - lastActivity >= 3
        if idle { setControlsVisible(false) }
        setCursorHidden(idle)
    }

    private func setCursorHidden(_ hidden: Bool) {
        guard cursorHidden != hidden else { return }
        cursorHidden = hidden
        if hidden { hideCursor() } else { showCursor() }
    }

    private func setControlsVisible(_ visible: Bool) {
        if model.fullscreenControlsVisible != visible { model.fullscreenControlsVisible = visible }
    }

    func stop() {
        fullscreenSubscription?.cancel(); fullscreenSubscription = nil
        timer?.invalidate(); timer = nil
        if let monitor { NSEvent.removeMonitor(monitor) }
        monitor = nil
        observers.forEach(NotificationCenter.default.removeObserver)
        observers.removeAll()
        setControlsVisible(false)
        setCursorHidden(false)
    }

    deinit { stop() }
}
