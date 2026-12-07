import SwiftUI
import PlayerCore
import PlayerPresentation

struct JumpToTimeView: View {
    @Bindable var model: PlayerModel
    var bookmarking = false
    /// The bookmark being renamed or moved, when the sheet was opened from one.
    private let editing: Bookmark?
    private var input: State<String>
    private var label: State<String>
    private let error = State<String?>(initialValue: nil)

    init(model: PlayerModel, bookmarking: Bool = false) {
        self.model = model
        self.bookmarking = bookmarking
        editing = bookmarking ? model.editingBookmark : nil
        // Start from the moment on screen: the usual reason to open this is to bookmark near it.
        let time = editing?.time ?? model.position
        input = State(initialValue: bookmarking && time.isFinite && time > 0 ? Self.entry(time) : "")
        label = State(initialValue: editing?.label ?? "")
    }

    /// Tenths are enough to land on the same bookmark, and the field stays readable.
    static func entry(_ seconds: Double) -> String {
        let tenths = Int((max(0, seconds) * 10).rounded(.down))
        let whole = tenths / 10, fraction = tenths % 10 == 0 ? "" : ".\(tenths % 10)"
        return (whole >= 3600 ? String(format: "%d:%02d:%02d", whole / 3600, whole / 60 % 60, whole % 60)
                : String(format: "%d:%02d", whole / 60, whole % 60)) + fraction
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text(!bookmarking ? "Jump to time" : editing == nil ? "Bookmark a time" : "Edit bookmark").font(.headline)
            TextField("hh:mm:ss, mm:ss, or seconds", text: input.projectedValue).onSubmit { jump() }
                .accessibilityLabel(bookmarking ? "Time to bookmark" : "Time to jump to")
            if bookmarking {
                TextField("Label (optional)", text: label.projectedValue).onSubmit { jump() }
                    .accessibilityLabel("Bookmark label")
            }
            Text("Duration: \(clockTime(model.duration))").font(.body).foregroundStyle(.secondary)
            if let error = error.wrappedValue { Text(error).font(.body).foregroundStyle(.red) }
            HStack {
                Spacer()
                Button("Cancel") { dismiss() }.keyboardShortcut(.cancelAction)
                Button(!bookmarking ? "Jump" : editing == nil ? "Bookmark" : "Save") { jump() }.keyboardShortcut(.defaultAction)
            }
        }.padding(24).frame(width: 360)
    }
    private func jump() {
        guard let time = PlaybackNavigation.time(input.wrappedValue), time <= model.duration else {
            error.wrappedValue = "Enter a valid time between 0:00 and \(clockTime(model.duration))."; return
        }
        if let editing {
            // An untouched time field keeps the bookmark's exact time.
            let unchanged = input.wrappedValue == Self.entry(editing.time)
            model.editBookmark(editing, time: unchanged ? editing.time : time, label: label.wrappedValue)
        } else if bookmarking { model.addBookmark(at: time, label: label.wrappedValue) }
        else { model.seek(time); model.save() }
        dismiss()
    }
    private func dismiss() {
        if bookmarking { model.showBookmarkTime = false }
        else { model.showJumpToTime = false }
    }
}
