import SwiftUI

struct NextFilePromptView: View {
    @ObservedObject var model: PlayerModel
    let prompt: NextFilePrompt
    private var remember = State<Bool>(initialValue: false)

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text("Load the next file?").font(.headline)
            Text("Playback has finished. Load and play \(prompt.next.lastPathComponent)?")
                .fixedSize(horizontal: false, vertical: true)
            Toggle("Remember this decision", isOn: remember.projectedValue)
                .toggleStyle(.checkbox)
            Text("You can change this in Settings → Playback → When a file finishes.")
                .font(.body).foregroundStyle(.secondary)
            HStack {
                Spacer()
                Button("Stay here") { respond(loadNext: false) }.keyboardShortcut(.cancelAction)
                Button("Load next") { respond(loadNext: true) }.keyboardShortcut(.defaultAction)
            }
        }
        .padding(24).frame(width: 400)
    }

    private func respond(loadNext: Bool) {
        model.respondToNextFile(prompt, loadNext: loadNext, remember: remember.wrappedValue)
    }
}
