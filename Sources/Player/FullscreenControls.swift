import AppKit
import PlayerPresentation

/// Reveals the fullscreen rail on pointer activity and balances cursor hiding.
final class FullscreenControls: NSObject {
    private let model: PlayerModel
    private weak var window: NSWindow?
    private let now: () -> TimeInterval
    private let isActive: () -> Bool
    private let hideCursor: () -> Void
    private let showCursor: () -> Void
    private var timer: Timer?
    private var observing = false
    private var deadline: TimeInterval?
    private let automatic: Bool
    private var wasInteracting = false
    private var trackingArea: NSTrackingArea?
    private weak var trackingView: NSView?
    private var monitor: Any?
    private var observers: [NSObjectProtocol] = []
    private var lastActivity: TimeInterval
    private var wasActive = false
    private var menuTracking = false
    private(set) var cursorHidden = false

    init(model: PlayerModel, window: NSWindow, automatic: Bool = true,
         now: @escaping () -> TimeInterval = { ProcessInfo.processInfo.systemUptime },
         isActive: (() -> Bool)? = nil,
         // hide()/unhide() keep a process-wide counter that can drift when a call lands
         // while the app is inactive or the pointer is elsewhere, leaving the cursor
         // hidden for seconds after it moves. The system-managed variant has no
         // counter and reveals the cursor on the first movement without our help.
         hideCursor: @escaping () -> Void = { NSCursor.setHiddenUntilMouseMoves(true) },
         showCursor: @escaping () -> Void = { NSCursor.setHiddenUntilMouseMoves(false) }) {
        self.automatic = automatic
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
        super.init()
        guard automatic else { return }
        monitor = NSEvent.addLocalMonitorForEvents(matching: [.mouseMoved, .leftMouseDragged, .rightMouseDragged,
            .otherMouseDragged, .leftMouseDown, .rightMouseDown, .leftMouseUp, .rightMouseUp, .scrollWheel]) { [weak self] event in
            if let self {
                if event.window === self.window { self.pointerActivity() }
                else { self.update() }
            }
            return event
        }
        for (name, tracking) in [(NSMenu.didBeginTrackingNotification, true), (NSMenu.didEndTrackingNotification, false)] {
            observers.append(NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                self?.menuTracking = tracking
                self?.pointerActivity()
            })
        }
        // Observe state transitions, not a repeating clock. The bridge re-reads the
        // model on the next run-loop pass, so the values are current.
        observing = true
        ObservationBridge(scheduler: RunLoopScheduler.shared).bind({ [weak self] in
            guard let self, self.observing else { return }
            let model = self.model
            _ = (model.media, model.isFullscreen, model.isSeeking, model.fullscreenControlsVisible,
                 model.showBookmarkTime, model.showClipExport, model.showEpisodes, model.showJumpToTime,
                 model.showShortcuts, model.showSubtitles, model.showVisualSubtitleSync)
        }) { [weak self] _ in
            guard let self, self.observing else { return }
            self.update()
        }
        for name in [NSWindow.didBecomeKeyNotification, NSWindow.didResignKeyNotification,
                     NSWindow.didBecomeMainNotification, NSWindow.didResignMainNotification,
                     NSWindow.didMiniaturizeNotification, NSWindow.didDeminiaturizeNotification,
                     NSWindow.didChangeOcclusionStateNotification, NSWindow.didMoveNotification,
                     NSWindow.didResizeNotification, NSWindow.willBeginSheetNotification,
                     NSWindow.didEndSheetNotification] {
            observers.append(NotificationCenter.default.addObserver(forName: name, object: window, queue: .main) { [weak self] _ in
                self?.update()
            })
        }
        for name in [NSApplication.didBecomeActiveNotification, NSApplication.didResignActiveNotification] {
            observers.append(NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                self?.update()
            })
        }
        if let view = window.contentView {
            let area = NSTrackingArea(rect: .zero, options: [.mouseEnteredAndExited, .activeAlways, .inVisibleRect], owner: self)
            trackingView = view; trackingArea = area; view.addTrackingArea(area)
        }
        update()
    }

    @objc func mouseEntered(_ event: NSEvent) { pointerActivity() }
    @objc func mouseExited(_ event: NSEvent) { update() }

    private func cancelHide() {
        timer?.invalidate(); timer = nil; deadline = nil
    }

    private func scheduleHide() {
        guard automatic else { return }
        let nextDeadline = lastActivity + 3
        guard deadline != nextDeadline else { return }
        cancelHide()
        deadline = nextDeadline
        let timer = Timer(timeInterval: max(0.001, nextDeadline - now()), repeats: false) { [weak self] _ in
            self?.timer = nil; self?.deadline = nil; self?.update()
        }
        timer.tolerance = 0.02
        self.timer = timer
        RunLoop.main.add(timer, forMode: .common)
    }

    var hasPendingHide: Bool { timer != nil }

    func pointerActivity() {
        lastActivity = now()
        update(reveal: true)
    }

    func update(reveal: Bool = false) {
        guard model.isFullscreen, model.media != nil, isActive() else {
            wasActive = false; wasInteracting = false
            cancelHide()
            setControlsVisible(false)
            setCursorHidden(false)
            return
        }
        if !wasActive { lastActivity = now() }
        wasActive = true
        let interacting = model.fullscreenControlsHovered || model.fullscreenPopoverOpen || model.isSeeking
            || model.showSubtitles || model.showEpisodes || model.showVisualSubtitleSync || model.showShortcuts || model.showJumpToTime || model.showBookmarkTime || model.showClipExport || window?.attachedSheet != nil || menuTracking
        if interacting || reveal || wasInteracting {
            lastActivity = now()
            setControlsVisible(true)
        }
        wasInteracting = interacting
        let idle = now() - lastActivity >= 3
        if idle { setControlsVisible(false) }
        setCursorHidden(idle)
        if interacting || idle { cancelHide() } else { scheduleHide() }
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
        observing = false
        cancelHide()
        if let area = trackingArea { trackingView?.removeTrackingArea(area) }
        trackingArea = nil; trackingView = nil
        if let monitor { NSEvent.removeMonitor(monitor) }
        monitor = nil
        observers.forEach(NotificationCenter.default.removeObserver)
        observers.removeAll()
        setControlsVisible(false)
        setCursorHidden(false)
    }

    deinit { stop() }
}
