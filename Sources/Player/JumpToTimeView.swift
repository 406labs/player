import SwiftUI
import PlayerPresentation

struct JumpToTimeView: View {
    @Bindable var model: PlayerModel
    var bookmarking = false
    private var entry: State<TimeEntry>
    private let error = State<String?>(initialValue: nil)

    init(model: PlayerModel, bookmarking: Bool = false) {
        self.model = model
        self.bookmarking = bookmarking
        entry = State(initialValue: TimeEntry(model: model, bookmarking: bookmarking))
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text(entry.wrappedValue.title).font(.headline)
            TextField("hh:mm:ss, mm:ss, or seconds", text: entry.projectedValue.time).onSubmit { jump() }
                .accessibilityLabel(bookmarking ? "Time to bookmark" : "Time to jump to")
            if entry.wrappedValue.showsLabel {
                TextField("Label (optional)", text: entry.projectedValue.label).onSubmit { jump() }
                    .accessibilityLabel("Bookmark label")
            }
            Text("Duration: \(clockTime(model.duration))").font(.body).foregroundStyle(.secondary)
            if let error = error.wrappedValue { Text(error).font(.body).foregroundStyle(.red) }
            HStack {
                Spacer()
                Button("Cancel") { dismiss() }.keyboardShortcut(.cancelAction)
                Button(entry.wrappedValue.actionTitle) { jump() }.keyboardShortcut(.defaultAction)
            }
        }.padding(24).frame(width: 360)
    }
    private func jump() {
        if let message = entry.wrappedValue.apply(to: model) { error.wrappedValue = message; return }
        dismiss()
    }
    private func dismiss() {
        if bookmarking { model.showBookmarkTime = false }
        else { model.showJumpToTime = false }
    }
}
