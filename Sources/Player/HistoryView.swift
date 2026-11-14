import SwiftUI
import PlayerCore

struct HistoryView: View {
    @ObservedObject var model: PlayerModel
    @ObservedObject private var preferences = PlayerPreferences.shared
    private var query = State<String>(initialValue: "")
    private var searchFocused = FocusState<Bool>()

    private var searching: Bool { !WordSearch(query.wrappedValue).isEmpty }
    private var results: [PlaybackHistoryEntry] { PlaybackHistoryEntry.search(model.history, query: query.wrappedValue) }

    private var featured: PlaybackHistoryEntry? {
        guard !searching, let latest = model.history.first, latest.isAvailable,
              !latest.isFinished, latest.position >= 1 else { return nil }
        return latest
    }

    private var days: [(date: Date, entries: [PlaybackHistoryEntry])] {
        let featuredID = featured?.id
        let entries = results.filter { $0.id != featuredID }
        let groups = Dictionary(grouping: entries) { Calendar.current.startOfDay(for: $0.lastPlayed) }
        return groups.keys.sorted(by: >).map { ($0, groups[$0] ?? []) }
    }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 28) {
                HStack(alignment: .firstTextBaseline) {
                    Text("History").font(.system(size: 28, weight: .semibold))
                    Text(searching ? "\(results.count) of \(model.history.count) files" : "\(model.history.count) \(model.history.count == 1 ? "file" : "files")")
                        .font(.system(size: 12)).foregroundStyle(.secondary)
                    Spacer()
                    historyIconButton("trash", label: "Clear all history") { model.clearHistory() }
                }

                HStack(spacing: 8) {
                    Image(systemName: "magnifyingglass").foregroundStyle(.secondary)
                    TextField("Search history · words in any order", text: query.projectedValue)
                        .textFieldStyle(.plain).accessibilityLabel("Search history")
                        .focused(searchFocused.projectedValue)
                        .help("Search filenames and folders. Matches all words in any order, ignoring punctuation, accents, and capitalization.")
                    if !query.wrappedValue.isEmpty {
                        Button { query.wrappedValue = "" } label: { Image(systemName: "xmark.circle.fill") }
                            .buttonStyle(.plain).foregroundStyle(.secondary).accessibilityLabel("Clear history search")
                    }
                }
                .font(.system(size: 13)).padding(11)
                .background(.primary.opacity(0.05), in: RoundedRectangle(cornerRadius: 8))

                if let entry = featured { resumeCard(entry) }
                if results.isEmpty {
                    VStack(spacing: 8) {
                        Text("No matching files").font(.system(size: 16, weight: .medium))
                        Text("Try fewer words or a different filename or folder.")
                            .font(.body).foregroundStyle(.secondary)
                        Button("Clear search") { query.wrappedValue = "" }.buttonStyle(.bordered).padding(.top, 6)
                    }.frame(maxWidth: .infinity).padding(.vertical, 32)
                }

                LazyVStack(alignment: .leading, spacing: 24) {
                    ForEach(days, id: \.date) { group in
                        VStack(alignment: .leading, spacing: 10) {
                            Text(dayTitle(group.date)).font(.system(size: 12, weight: .semibold)).foregroundStyle(.secondary)
                            VStack(spacing: 6) {
                                ForEach(group.entries) { entry in historyRow(entry) }
                            }
                        }
                    }
                }
            }
            .frame(maxWidth: 960).padding(32).frame(maxWidth: .infinity)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(preferences.canvas)
        .onAppear { searchFocused.wrappedValue = true }
    }

    private func dayTitle(_ date: Date) -> String {
        if Calendar.current.isDateInToday(date) { return "Today" }
        if Calendar.current.isDateInYesterday(date) { return "Yesterday" }
        return date.formatted(.dateTime.month(.wide).day().year())
    }

    private func resumeCard(_ entry: PlaybackHistoryEntry) -> some View {
        HStack(alignment: .top, spacing: 0) {
            Button { model.openHistory(entry) } label: {
                VStack(alignment: .leading, spacing: 18) {
                    HStack {
                        Text("LAST PLAYED")
                            .font(.system(size: 12, weight: .semibold)).tracking(1.2).foregroundStyle(accent)
                        Spacer()
                        Text(dayTitle(entry.lastPlayed)).font(.system(size: 12)).foregroundStyle(.secondary)
                    }
                    VStack(alignment: .leading, spacing: 7) {
                        Text(entry.url.deletingPathExtension().lastPathComponent)
                            .font(.system(size: 22, weight: .semibold)).foregroundStyle(.primary)
                            .lineLimit(2).multilineTextAlignment(.leading)
                        Label(entry.url.deletingLastPathComponent().lastPathComponent, systemImage: "folder")
                            .font(.system(size: 12)).foregroundStyle(.secondary).lineLimit(1)
                    }
                    VStack(spacing: 10) {
                        progress(entry, height: 5)
                        HStack(spacing: 8) {
                            Text(clockTime(entry.position)).font(.system(size: 12)).monospacedDigit().foregroundStyle(.secondary)
                            Spacer()
                            if entry.duration > 0 {
                                Text("\(clockTime(max(0, entry.duration - entry.position))) left")
                                    .font(.system(size: 12)).monospacedDigit().foregroundStyle(.secondary)
                            }
                        }
                    }
                }
                .padding(22).frame(maxWidth: .infinity, alignment: .leading).contentShape(Rectangle())
            }
            .buttonStyle(.plain).help(entry.url.path)
            .accessibilityLabel("Resume \(entry.url.deletingPathExtension().lastPathComponent) at \(clockTime(entry.position))")
            fileActions(entry).padding(.top, 14).padding(.trailing, 12)
        }
        .modifier(HistorySurface(featured: true))
    }

    private func historyRow(_ entry: PlaybackHistoryEntry) -> some View {
        let available = entry.isAvailable
        return HStack(spacing: 0) {
            Button { model.openHistory(entry) } label: {
                HStack(spacing: 14) {
                    Image(systemName: !available ? "externaldrive.badge.questionmark" : entry.isFinished ? "checkmark" : "play.fill")
                        .font(.system(size: 14, weight: .medium))
                        .foregroundStyle(available && !entry.isFinished ? accent : Color.secondary)
                        .frame(width: 36, height: 36)
                    VStack(alignment: .leading, spacing: 5) {
                        Text(entry.url.deletingPathExtension().lastPathComponent)
                            .font(.system(size: 13, weight: .medium)).foregroundStyle(.primary).lineLimit(1)
                        Text(entry.url.deletingLastPathComponent().lastPathComponent)
                            .font(.system(size: 12)).foregroundStyle(.secondary).lineLimit(1)
                        if !available {
                            Text("Unavailable").font(.system(size: 12)).foregroundStyle(.secondary)
                        }
                    }.frame(maxWidth: .infinity, alignment: .leading)
                    if available && !entry.isFinished && entry.position >= 1 {
                        VStack(alignment: .trailing, spacing: 7) {
                            Text(clockTime(entry.position) + (entry.duration > 0 ? " / \(clockTime(entry.duration))" : ""))
                                .font(.system(size: 12)).monospacedDigit().foregroundStyle(.secondary)
                            if entry.duration > 0 { progress(entry, height: 4) }
                        }.frame(width: 140, alignment: .trailing)
                    }
                }
                .padding(14).contentShape(Rectangle())
            }
            .buttonStyle(.plain).disabled(!available)
            .help(available ? "\(entry.isFinished ? "Play again" : entry.position >= 1 ? "Continue" : "Play") · \(entry.url.path)" : "Reconnect the drive or reopen the file from its new location")
            .accessibilityLabel("\(entry.isFinished ? "Play again" : entry.position >= 1 ? "Continue" : "Play") \(entry.url.deletingPathExtension().lastPathComponent)")
            fileActions(entry).padding(.trailing, 10)
        }
        .modifier(HistorySurface())
    }

    private func progress(_ entry: PlaybackHistoryEntry, height: CGFloat) -> some View {
        GeometryReader { geometry in
            Capsule().fill(.primary.opacity(0.09))
                .overlay(alignment: .leading) {
                    Capsule().fill(entry.isFinished ? Color.secondary.opacity(0.5) : accent)
                        .frame(width: geometry.size.width * min(1, max(0, entry.position / max(entry.duration, 1))))
                }
        }
        .frame(height: height)
        .accessibilityLabel("\(entry.percent) percent watched")
    }

    private func fileActions(_ entry: PlaybackHistoryEntry) -> some View {
        HStack(spacing: 6) {
            historyIconButton("folder", label: "Show in Finder") {
                NSWorkspace.shared.activateFileViewerSelecting([entry.url])
            }.disabled(!entry.isAvailable)
            historyIconButton("xmark", label: "Remove from history · keeps the file") { model.removeHistory(entry) }
        }
    }

    private func historyIconButton(_ symbol: String, label: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: symbol).font(.system(size: 12)).frame(width: 28, height: 28)
        }
        .buttonStyle(HistoryIconButtonStyle()).help(label).accessibilityLabel(label)
    }
}

private struct HistorySurface: ViewModifier {
    var featured = false
    @ObservedObject private var preferences = PlayerPreferences.shared
    private var hovered = State<Bool>(initialValue: false)

    func body(content: Content) -> some View {
        // Capture the observed color so the GeometryReader overlay updates with the skin.
        let accent = preferences.accentColor
        return content
            .background {
                RoundedRectangle(cornerRadius: featured ? 14 : 9)
                    .fill(featured ? accent.opacity(hovered.wrappedValue ? 0.1 : 0.055) : Color.primary.opacity(hovered.wrappedValue ? 0.065 : 0.025))
                    .overlay {
                        if featured {
                            GeometryReader { geometry in
                                Image(systemName: "play.fill")
                                    .resizable().scaledToFit()
                                    .foregroundStyle(accent.opacity(0.055))
                                    .frame(width: geometry.size.height * 1.18, height: geometry.size.height * 1.18)
                                    .position(x: geometry.size.width - geometry.size.height * 0.7, y: geometry.size.height / 2)
                            }
                            .clipShape(RoundedRectangle(cornerRadius: 14))
                            .allowsHitTesting(false).accessibilityHidden(true)
                        }
                    }
            }
            .overlay {
                RoundedRectangle(cornerRadius: featured ? 14 : 9)
                    .stroke(featured ? accent.opacity(0.22) : Color.primary.opacity(0.07)).allowsHitTesting(false)
            }
            .contentShape(Rectangle())
            .onHover { hovered.wrappedValue = $0 }
    }
}

private struct HistoryIconButtonStyle: ButtonStyle {
    @Environment(\.isEnabled) private var enabled

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .foregroundStyle(.secondary)
            .background(.primary.opacity(configuration.isPressed ? 0.12 : 0.045), in: RoundedRectangle(cornerRadius: 6))
            .overlay(RoundedRectangle(cornerRadius: 6).stroke(.primary.opacity(0.08)))
            .contentShape(RoundedRectangle(cornerRadius: 6))
            .opacity(enabled ? 1 : 0.35)
    }
}
