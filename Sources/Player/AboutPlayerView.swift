import SwiftUI

struct AboutPlayerView: View {
    @ObservedObject var updates: PlayerUpdate
    @ObservedObject private var preferences = PlayerPreferences.shared

    private let project = URL(string: "https://github.com/406labs/player")!
    private static let width: CGFloat = 620

    @MainActor static func makeWindow(updates: PlayerUpdate) -> NSWindow {
        let panel = NSWindow(contentRect: .zero, styleMask: [.titled, .closable], backing: .buffered, defer: false)
        let content = AboutPlayerView(updates: updates).onGeometryChange(for: CGSize.self) { $0.size } action: { [weak panel] size in
            DispatchQueue.main.async {
                guard let panel, size.width > 0, size.height > 0, panel.contentView?.bounds.size != size else { return }
                panel.setContentSize(size)
            }
        }
        let controller = NSHostingController(rootView: content)
        // The content owns its ideal height. Only resize after layout, so AppKit
        // doesn't feed the changing window bounds back into SwiftUI constraints.
        controller.sizingOptions = []
        panel.contentViewController = controller
        panel.setContentSize(controller.sizeThatFits(in: CGSize(width: width, height: 0)))
        panel.title = "About Player"
        panel.isReleasedWhenClosed = false
        panel.center()
        return panel
    }

    private var palette: ThemePalette { preferences.currentPalette }

    var body: some View {
        HStack(spacing: 0) {
            identity
            Divider()
            VStack(alignment: .leading, spacing: 18) {
                VStack(alignment: .leading, spacing: 8) {
                    HStack(spacing: 10) {
                        Text("Software Update").font(.headline)
                        Spacer()
                        updateActions
                    }
                    updateStatus
                }
                Divider()
                VStack(alignment: .leading, spacing: 13) {
                    Text("Credits").font(.headline)
                    Grid(alignment: .leadingFirstTextBaseline, horizontalSpacing: 22, verticalSpacing: 9) {
                        credit("Development", "406 Labs and contributors")
                        credit("Playback and export", "mpv and FFmpeg")
                        credit("Audio fingerprints", "Chromaprint")
                        credit("Subtitles and TV data", "OpenSubtitles and TVmaze")
                    }
                }
                Divider()
                footer
            }
            .padding(.horizontal, 24)
            .padding(.top, 32)
            .padding(.bottom, 20)
            .frame(maxWidth: .infinity, alignment: .leading)
        }
        .frame(width: Self.width)
        .fixedSize(horizontal: false, vertical: true)
        .foregroundStyle(palette.foreground)
        .background(palette.surface)
        .tint(palette.accentColor)
        .preferredColorScheme(palette.colorScheme)
    }

    private var identity: some View {
        VStack(spacing: 0) {
            Image(nsImage: NSApp.applicationIconImage)
                .resizable().frame(width: 96, height: 96)
                .shadow(color: .black.opacity(0.16), radius: 8, y: 4)
                .accessibilityHidden(true)
            Text("Player")
                .font(.system(size: 29, weight: .semibold))
                .padding(.top, 7)
            VStack(spacing: 3) {
                if let version = updates.version {
                    Text("Version \(version)").font(.callout)
                    if let build = updates.build { Text("Build \(build)").font(.caption) }
                } else {
                    Text("Development build").font(.callout)
                }
            }
            .foregroundStyle(palette.secondary)
            .textSelection(.enabled)
            .padding(.top, 6)
        }
        .frame(width: 174)
        .frame(maxHeight: .infinity)
        .background {
            LinearGradient(colors: [palette.accentColor.opacity(0.16), palette.accentColor.opacity(0.04)],
                           startPoint: .topLeading, endPoint: .bottomTrailing)
        }
    }

    private func credit(_ role: String, _ name: String) -> some View {
        GridRow {
            Text(role).foregroundStyle(palette.secondary)
            Text(name).fontWeight(.medium)
        }
        .font(.callout)
    }

    private var footer: some View {
        HStack(spacing: 20) {
            Link(destination: project) {
                Label("Project on GitHub", systemImage: "arrow.up.right.square")
            }
            if let folder = Bundle.main.resourceURL?.appendingPathComponent("Licenses"),
               FileManager.default.fileExists(atPath: folder.path) {
                Button { NSWorkspace.shared.open(folder) } label: {
                    Label("Licenses", systemImage: "doc.text")
                }
            } else {
                Link(destination: project.appendingPathComponent("blob/main/LICENSE")) {
                    Label("GPL-3.0-or-later", systemImage: "doc.text")
                }
            }
        }
        .font(.callout)
        .buttonStyle(.link)
    }

    @ViewBuilder private var updateActions: some View {
        switch updates.phase {
        case .idle, .current, .failed:
            Button("Check for Updates…") { updates.check() }
        case .available(let release):
            Button("Download Update") { updates.download(release) }.buttonStyle(.borderedProminent)
        case .downloading:
            Button("Cancel") { updates.discard() }
        case .ready:
            Button("Discard") { updates.discard() }
            Button("Install and Restart") { updates.install() }.buttonStyle(.borderedProminent)
        case .checking, .verifying:
            ProgressView().controlSize(.small)
        }
    }

    @ViewBuilder private var updateStatus: some View {
        switch updates.phase {
        case .idle: EmptyView()
        case .checking: Text("Checking for updates…")
        case .current: Label("You’re up to date.", systemImage: "checkmark.circle")
        case .available(let release): Text("Player \(release.version) is available.")
        case .downloading(let progress):
            ProgressView(value: progress) {
                Text("Downloading… \(progress.formatted(.percent.precision(.fractionLength(0))))").monospacedDigit()
            }
        case .verifying: Text("Verifying the download…")
        case .ready(let version): Text("Player \(version) is ready to install.")
        case .failed(let message): Text(message).fixedSize(horizontal: false, vertical: true).textSelection(.enabled)
        }
    }
}
