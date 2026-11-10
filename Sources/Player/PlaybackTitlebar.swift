import AppKit
import Combine

/// Playback information shares the native title bar with the window controls.
final class PlaybackTitlebar: NSObject, NSToolbarDelegate {
    private let model: PlayerModel
    private weak var window: NSWindow?
    private let toolbar = NSToolbar(identifier: "PlayerPlaybackTitlebar")
    private let countLabel = NSTextField(labelWithString: "")
    private var subscription: AnyCancellable?
    private static let count = NSToolbarItem.Identifier("PlayerFolderPosition")

    init(model: PlayerModel, window: NSWindow) {
        self.model = model
        self.window = window
        super.init()
        countLabel.font = .monospacedDigitSystemFont(ofSize: 11, weight: .regular)
        countLabel.textColor = .secondaryLabelColor
        countLabel.alignment = .right
        countLabel.setAccessibilityLabel("Position in folder")
        countLabel.toolTip = "Position in folder"
        toolbar.delegate = self
        toolbar.displayMode = .iconOnly
        toolbar.allowsUserCustomization = false
        toolbar.autosavesConfiguration = false
        window.toolbarStyle = .unifiedCompact
        window.toolbar = toolbar
        subscription = model.$media.combineLatest(model.$folderQueue, model.$isFullscreen)
            .receive(on: RunLoop.main)
            .sink { [weak self] _ in self?.refresh() }
        refresh()
    }

    private func refresh() {
        guard let window else { return }
        window.title = model.media?.deletingPathExtension().lastPathComponent ?? "Player"
        window.subtitle = model.media?.deletingLastPathComponent().lastPathComponent ?? ""
        let visible = model.media != nil && !model.isFullscreen
        window.titleVisibility = visible ? .visible : .hidden
        toolbar.isVisible = visible
        if let queue = model.folderQueue, model.media != nil, queue.files.count > 1 {
            countLabel.stringValue = "\(queue.currentIndex + 1) / \(queue.files.count)"
        } else {
            countLabel.stringValue = ""
        }
        countLabel.sizeToFit()
    }

    func toolbarDefaultItemIdentifiers(_ toolbar: NSToolbar) -> [NSToolbarItem.Identifier] {
        [.flexibleSpace, Self.count]
    }

    func toolbarAllowedItemIdentifiers(_ toolbar: NSToolbar) -> [NSToolbarItem.Identifier] {
        toolbarDefaultItemIdentifiers(toolbar)
    }

    func toolbar(_ toolbar: NSToolbar, itemForItemIdentifier identifier: NSToolbarItem.Identifier,
                 willBeInsertedIntoToolbar flag: Bool) -> NSToolbarItem? {
        let item = NSToolbarItem(itemIdentifier: identifier)
        switch identifier {
        case Self.count:
            item.label = "Position in folder"
            item.view = countLabel
            item.visibilityPriority = .high
        default: return nil
        }
        return item
    }
}
