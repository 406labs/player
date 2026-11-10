import SwiftUI
import PlayerCore

struct JumpToTimeView: View {
    @ObservedObject var model: PlayerModel
    private var input = State<String>(initialValue: "")
    private var error = State<String?>(initialValue: nil)
    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text("Jump to time").font(.headline)
            TextField("hh:mm:ss, mm:ss, or seconds", text: input.projectedValue).onSubmit { jump() }
                .accessibilityLabel("Time to jump to")
            Text("Duration: \(clockTime(model.duration))").font(.caption).foregroundStyle(.secondary)
            if let error = error.wrappedValue { Text(error).font(.caption).foregroundStyle(.red) }
            HStack {
                Spacer()
                Button("Cancel") { model.showJumpToTime = false }.keyboardShortcut(.cancelAction)
                Button("Jump") { jump() }.keyboardShortcut(.defaultAction)
            }
        }.padding(24).frame(width: 360)
    }
    private func jump() {
        guard let time = PlaybackNavigation.time(input.wrappedValue), time <= model.duration else {
            error.wrappedValue = "Enter a valid time between 0:00 and \(clockTime(model.duration))."; return
        }
        model.seek(time); model.save(); model.showJumpToTime = false
    }
}
