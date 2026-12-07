import SwiftUI
import PlayerCore
import PlayerPresentation

/// An inline drawer keeps the video visible while choosing both cut points.
struct ClipExportView: View {
    @Bindable var model: PlayerModel
    @Bindable var exporter: ClipExportController
    private var editable: Bool { !exporter.running && exporter.outputs.isEmpty && exporter.source?.media == model.media }

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 12) {
                Label("Trim clip", systemImage: "scissors").font(.headline)
                if let length = exporter.rangeDuration {
                    Text(ClipSelection.timestamp(length)).font(.system(.caption, design: .monospaced)).foregroundStyle(.secondary)
                }
                Spacer()
                Button { model.previewClip() } label: {
                    Label(model.isPreviewingClip ? "Stop preview" : "Play selection", systemImage: model.isPreviewingClip ? "stop.fill" : "play.fill")
                }.disabled(!editable || exporter.selection == nil)
                Button("Fit selection") { exporter.fitSelection() }.disabled(!editable)
                Button("Full video") { exporter.showEntireVideo() }.disabled(!editable)
                Button { exporter.zoom(2) } label: { Image(systemName: "minus.magnifyingglass") }.help("Zoom out").disabled(!editable)
                Button { exporter.zoom(0.5) } label: { Image(systemName: "plus.magnifyingglass") }.help("Zoom in").disabled(!editable)
                Button { model.showClipExport = false } label: { Image(systemName: "xmark") }.help(exporter.running ? "Hide export progress" : "Close clip editor")
            }
            PlaybackProgressReader(progress: model.playbackProgress, enabled: model.showClipExport) {
                ClipRangeTimeline(model: model, exporter: exporter).frame(height: 82).disabled(!editable)
            }
            HStack(spacing: 14) {
                edgeControls("Start", edge: .start, text: $exporter.startText)
                edgeControls("End", edge: .end, text: $exporter.endText)
                Spacer(minLength: 0)
                Text("Scroll to pan · ⌘ scroll to zoom").font(.caption).foregroundStyle(.secondary)
            }
            Divider()
            HStack(spacing: 12) {
                TextField("Clip name", text: $exporter.name).textFieldStyle(.roundedBorder).accessibilityLabel("Clip name").disabled(!editable)
                Picker("Output", selection: $exporter.mode) {
                    ForEach(exporter.source?.modes ?? []) { Text($0.title).tag($0) }
                }.labelsHidden().frame(width: 245).disabled(!editable)
                if exporter.running {
                    ProgressView(value: exporter.progress).frame(width: 100)
                    Button(exporter.cancelling ? "Cancelling…" : "Cancel export") { exporter.cancel() }.disabled(exporter.cancelling)
                } else if !exporter.outputs.isEmpty {
                    Button("Show exported files") { exporter.reveal() }
                } else {
                    Button("Choose folder & export…") { model.stopClipPreview(); exporter.chooseDestination() }
                        .buttonStyle(.borderedProminent).disabled(!editable || exporter.selection == nil)
                }
            }
            HStack(spacing: 12) {
                Picker("Subtitles", selection: $exporter.subtitleID) {
                    Text("No subtitles").tag(0)
                    ForEach(exporter.subtitleTracks) { track in
                        Text(track.title + (exporter.canExportSubtitle(track) ? "" : " · unavailable as SRT"))
                            .tag(track.id).disabled(!exporter.canExportSubtitle(track))
                    }
                }.frame(maxWidth: 360).disabled(!editable || exporter.subtitleTracks.isEmpty)
                    .help("Subtitles are saved as a separate SRT, with saved timing corrections. ASS styling and image subtitles aren’t supported in SRT.")
                if exporter.mode.includesAudio { Text("Audio: \(exporter.audioTitle)").font(.caption).lineLimit(1).foregroundStyle(.secondary) }
                Spacer(minLength: 0)
                Text("MP4 · M4A · SRT").font(.caption).foregroundStyle(.secondary)
                    .help("Each export gets a new folder. Audio uses its original timing; subtitle timing is adjusted to the clip.")
            }
            if let error = exporter.error { Text(error).font(.caption).foregroundStyle(.red).lineLimit(2).textSelection(.enabled) }
            else if exporter.selection == nil { Text("Enter valid start and end times, with the end after the start and within this file.").font(.caption).foregroundStyle(.red) }
            else if !exporter.outputs.isEmpty { Text("Exported \(exporter.outputs.count) file(s)").font(.caption).foregroundStyle(.secondary) }
            else { Text("Drag the handles to trim, the top of the selection to move it, or the pictures to scrub. − / + adjusts one frame.")
                .font(.caption).foregroundStyle(.secondary) }
        }
        .padding(.horizontal, 16).padding(.vertical, 12)
        .background(PlayerPreferences.shared.surface)
        .onChange(of: exporter.startText) { _, _ in model.stopClipPreview() }
        .onChange(of: exporter.endText) { _, _ in model.stopClipPreview() }
    }

    private func edgeControls(_ title: String, edge: ClipSelection.Edge, text: Binding<String>) -> some View {
        HStack(spacing: 5) {
            Text(title).font(.caption).foregroundStyle(.secondary)
            TextField("mm:ss.mmm", text: text).font(.system(.callout, design: .monospaced)).textFieldStyle(.roundedBorder)
                .frame(width: 106).accessibilityLabel("Clip \(title.lowercased())")
                .onSubmit {
                    guard let time = PlaybackNavigation.time(text.wrappedValue) else { return }
                    model.adjustClipEdge(edge, to: time); exporter.fitSelection()
                }
            Button { adjust(edge, delta: -model.clipFrameStep) } label: { Image(systemName: "minus") }
                .help("Move \(title.lowercased()) back one frame").accessibilityLabel("Move \(title.lowercased()) back one frame")
            Button { adjust(edge, delta: model.clipFrameStep) } label: { Image(systemName: "plus") }
                .help("Move \(title.lowercased()) forward one frame").accessibilityLabel("Move \(title.lowercased()) forward one frame")
            Button { model.adjustClipEdge(edge, to: model.position); exporter.fitSelection() } label: { Image(systemName: "scope") }
                .help("Set \(title.lowercased()) to the playhead").accessibilityLabel("Set \(title.lowercased()) to the playhead")
        }.buttonStyle(SubtitleButtonStyle(iconOnly: true)).disabled(!editable)
    }
    private func adjust(_ edge: ClipSelection.Edge, delta: Double) {
        guard let selection = exporter.selection else { return }
        model.adjustClipEdge(edge, to: (edge == .start ? selection.start : selection.end) + delta)
    }
}

struct ClipExportStatusView: View {
    @Bindable var model: PlayerModel
    @Bindable var exporter: ClipExportController
    var body: some View {
        if !model.showClipExport && (exporter.running || !exporter.outputs.isEmpty || exporter.error != nil) {
            HStack(spacing: 12) {
                Image(systemName: "scissors")
                if exporter.running {
                    ProgressView(value: exporter.progress).frame(width: 90)
                    Text(exporter.cancelling ? "Cancelling export…" : "Exporting clip · \(Int(exporter.progress * 100))%")
                    Spacer()
                    Button("Details") { model.showClipExport = true }
                    Button("Cancel") { exporter.cancel() }.disabled(exporter.cancelling)
                } else {
                    Text(exporter.error ?? "Clip exported").lineLimit(2)
                    Spacer()
                    if !exporter.outputs.isEmpty { Button("Show in Finder") { exporter.reveal() } }
                    Button { exporter.clearResult() } label: { Image(systemName: "xmark") }.accessibilityLabel("Dismiss export status")
                }
            }.font(.callout).padding(12).background(Color.primary.opacity(0.06))
        }
    }
}
