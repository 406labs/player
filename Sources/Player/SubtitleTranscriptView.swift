import AppKit
import SwiftUI

struct SubtitleTranscriptRow: Identifiable, Equatable {
    let id: Int
    let time: Double
    let text: String
}

/// Only cue changes and the beginning/end of a pane resize update the list.
struct SubtitleTranscriptView: View, Equatable {
    let rows: [SubtitleTranscriptRow]
    let activeIDs: Set<Int>
    let currentID: Int?
    let selectedID: Int?
    let sourceID: String
    let search: String
    let emptyMessage: String
    let visible: Bool
    let paneIsResizing: Bool
    let select: (Int) -> Void
    let seek: (Double) -> Void
    @ObservedObject private var preferences = PlayerPreferences.shared
    private var following = State<Bool>(initialValue: true)

    init(rows: [SubtitleTranscriptRow], activeIDs: Set<Int>, currentID: Int?, selectedID: Int?,
         sourceID: String, search: String, emptyMessage: String, visible: Bool = true, isResizing: Bool = false,
         select: @escaping (Int) -> Void, seek: @escaping (Double) -> Void) {
        self.rows = rows; self.activeIDs = activeIDs; self.currentID = currentID; self.selectedID = selectedID
        self.sourceID = sourceID; self.search = search; self.emptyMessage = emptyMessage
        self.select = select; self.seek = seek
        self.visible = visible
        paneIsResizing = isResizing
    }

    static func == (lhs: Self, rhs: Self) -> Bool {
        lhs.rows == rhs.rows && lhs.activeIDs == rhs.activeIDs && lhs.currentID == rhs.currentID
            && lhs.selectedID == rhs.selectedID && lhs.sourceID == rhs.sourceID
            && lhs.search == rhs.search && lhs.emptyMessage == rhs.emptyMessage
            && lhs.visible == rhs.visible && lhs.paneIsResizing == rhs.paneIsResizing
    }

    private var canFollow: Bool { search.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty }

    var body: some View {
        ScrollViewReader { proxy in
            VStack(spacing: 0) {
                HStack {
                    Text("\(rows.count) lines")
                    Spacer()
                    Button {
                        following.wrappedValue.toggle()
                        scrollToCurrent(proxy)
                    } label: {
                        Label(following.wrappedValue && canFollow ? "Following" : "Follow playback",
                              systemImage: following.wrappedValue && canFollow ? "location.fill" : "location")
                    }
                    .buttonStyle(SubtitleButtonStyle(selected: following.wrappedValue && canFollow))
                    .disabled(!canFollow)
                    .help(canFollow ? "Keep the current subtitle in view. Scrolling or selecting a line pauses following." : "Clear search to follow playback")
                }
                .font(.system(size: 12, weight: .medium)).foregroundStyle(.secondary)
                .padding(.top, 16).padding(.bottom, 10)
                ScrollView {
                    LazyVStack(alignment: .leading, spacing: 5) {
                        if rows.isEmpty {
                            Text(emptyMessage).font(.body).foregroundStyle(.secondary)
                                .padding(.vertical, 25).frame(maxWidth: .infinity, alignment: .leading)
                        }
                        ForEach(rows) { row in
                            cueRow(row).id(row.id)
                        }
                    }
                    // The overlay scrollbar gets its own gutter, outside the row actions.
                    .padding(.trailing, 18)
                    .background(SubtitleScrollObserver { following.wrappedValue = false })
                }
            }
            .background(GeometryReader { geometry in
                Color.clear.onChange(of: geometry.size) { _, _ in
                    if visible && !paneIsResizing { DispatchQueue.main.async { scrollToCurrent(proxy) } }
                }
            })
            .onAppear { DispatchQueue.main.async { scrollToCurrent(proxy) } }
            .onChange(of: currentID) { _, _ in scrollToCurrent(proxy) }
            .onChange(of: paneIsResizing) { _, resizing in
                // The last animation tick arrives before SwiftUI commits the
                // final pane geometry. Recenter once that layout has settled.
                if !resizing { DispatchQueue.main.async { scrollToCurrent(proxy) } }
            }
            .onChange(of: visible) { _, visible in
                if visible {
                    following.wrappedValue = true
                    DispatchQueue.main.async { scrollToCurrent(proxy) }
                }
            }
            .onChange(of: rows) { _, _ in scrollToCurrent(proxy) }
            .onChange(of: sourceID) { _, _ in
                following.wrappedValue = true
                scrollToCurrent(proxy)
            }
        }
    }

    private func scrollToCurrent(_ proxy: ScrollViewProxy) {
        guard visible, !paneIsResizing, following.wrappedValue, canFollow, let currentID,
              rows.contains(where: { $0.id == currentID }) else { return }
        // Scroll once per cue, without queuing animations as playback advances or seeks.
        proxy.scrollTo(currentID, anchor: .center)
    }

    private func cueRow(_ row: SubtitleTranscriptRow) -> some View {
        let active = activeIDs.contains(row.id)
        let selected = selectedID == row.id
        return HStack(alignment: .top, spacing: 10) {
            VStack(alignment: .leading, spacing: 5) {
                HStack {
                    Text(clockTime(row.time)).monospacedDigit()
                    if active { Label("Now", systemImage: "speaker.wave.2.fill") }
                }.font(.system(size: 12)).foregroundStyle(active ? accent : Color.secondary)
                Text(row.text).font(.body).lineSpacing(3).frame(maxWidth: .infinity, alignment: .leading)
            }
            Button { seek(row.time) } label: {
                Image(systemName: "play.fill")
            }.buttonStyle(SubtitleButtonStyle(iconOnly: true)).help("Jump to this subtitle")
                .accessibilityLabel("Jump to subtitle at \(clockTime(row.time))")
        }
        .padding(11)
        .background(active ? accent.opacity(0.14) : Color.primary.opacity(0.025), in: RoundedRectangle(cornerRadius: 8))
        .overlay(RoundedRectangle(cornerRadius: 8).stroke(selected ? Color.primary.opacity(0.6) : .clear).allowsHitTesting(false))
        .contentShape(Rectangle())
        .onTapGesture { following.wrappedValue = false; select(row.id) }
    }
}

/// Native live-scroll notifications distinguish browsing from programmatic scrollTo calls.
private struct SubtitleScrollObserver: NSViewRepresentable {
    let onScroll: () -> Void
    func makeNSView(context: Context) -> ObserverView {
        let view = ObserverView()
        view.identifier = NSUserInterfaceItemIdentifier("subtitle.transcript-scroll-observer")
        return view
    }
    func updateNSView(_ view: ObserverView, context: Context) { view.onScroll = onScroll }
    static func dismantleNSView(_ view: ObserverView, coordinator: ()) { view.stopObserving() }

    final class ObserverView: NSView {
        var onScroll: (() -> Void)?
        private var observer: NSObjectProtocol?
        override func viewDidMoveToWindow() {
            super.viewDidMoveToWindow()
            stopObserving()
            guard window != nil else { return }
            DispatchQueue.main.async { [weak self] in
                guard let self, self.window != nil, let scrollView = self.enclosingScrollView else { return }
                self.stopObserving()
                self.observer = NotificationCenter.default.addObserver(forName: NSScrollView.willStartLiveScrollNotification,
                    object: scrollView, queue: .main) { [weak self] _ in self?.onScroll?() }
            }
        }
        func stopObserving() {
            if let observer { NotificationCenter.default.removeObserver(observer) }
            observer = nil
        }
        override func hitTest(_ point: NSPoint) -> NSView? { nil }
        deinit { stopObserving() }
    }
}
