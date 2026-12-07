import SwiftUI
import PlayerPresentation

struct NextFilePromptView: View {
    @Bindable var model: PlayerModel
    @ObservedObject var preferences = PlayerPreferences.shared
    let prompt: NextFilePrompt
    private let remember = State<Bool>(initialValue: false)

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
                Button("Back to history") { respond(loadNext: false) }.keyboardShortcut(.cancelAction)
                Button("Load next") { respond(loadNext: true) }
                    .buttonStyle(NextFileButtonStyle())
                    .keyboardShortcut(.defaultAction)
            }
        }
        .padding(24).frame(width: 400)
        .tint(preferences.accentColor)
    }

    private func respond(loadNext: Bool) {
        model.respondToNextFile(prompt, loadNext: loadNext, remember: remember.wrappedValue)
    }
}

private struct NextFileButtonStyle: ButtonStyle {
    @ObservedObject var preferences = PlayerPreferences.shared

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .foregroundStyle(preferences.accentForeground)
            .padding(.horizontal, 8)
            .padding(.vertical, 2)
            .background(preferences.accentColor, in: RoundedRectangle(cornerRadius: 5))
            .brightness(configuration.isPressed ? -0.1 : 0)
    }
}
