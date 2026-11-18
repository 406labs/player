import SwiftUI
import PlayerCore

struct JumpToTimeView: View {
    @ObservedObject var model: PlayerModel
    var bookmarking = false
    private var input = State<String>(initialValue: "")
    private var error = State<String?>(initialValue: nil)
    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text(bookmarking ? "Bookmark a time" : "Jump to time").font(.headline)
            TextField("hh:mm:ss, mm:ss, or seconds", text: input.projectedValue).onSubmit { jump() }
                .accessibilityLabel(bookmarking ? "Time to bookmark" : "Time to jump to")
            Text("Duration: \(clockTime(model.duration))").font(.body).foregroundStyle(.secondary)
            if let error = error.wrappedValue { Text(error).font(.body).foregroundStyle(.red) }
            HStack {
                Spacer()
                Button("Cancel") { dismiss() }.keyboardShortcut(.cancelAction)
                Button(bookmarking ? "Bookmark" : "Jump") { jump() }.keyboardShortcut(.defaultAction)
            }
        }.padding(24).frame(width: 360)
    }
    private func jump() {
        guard let time = PlaybackNavigation.time(input.wrappedValue), time <= model.duration else {
            error.wrappedValue = "Enter a valid time between 0:00 and \(clockTime(model.duration))."; return
        }
        if bookmarking { model.addBookmark(at: time) }
        else { model.seek(time); model.save() }
        dismiss()
    }
    private func dismiss() {
        if bookmarking { model.showBookmarkTime = false }
        else { model.showJumpToTime = false }
    }
}
