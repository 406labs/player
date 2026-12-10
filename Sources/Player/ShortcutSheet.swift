import SwiftUI
import PlayerPresentation

struct ShortcutSheet: View {
    @Bindable var model: PlayerModel
    @ObservedObject var preferences = PlayerPreferences.shared

    var body: some View {
        VStack(alignment: .leading, spacing: 24) {
            HStack(spacing: 12) {
                Image(systemName: "keyboard").font(.system(size: 26)).foregroundStyle(preferences.accentColor)
                Text("Keyboard shortcuts").font(.system(size: 20, weight: .semibold))
                Spacer()
            }
            HStack(alignment: .top, spacing: 32) {
                VStack(alignment: .leading, spacing: 24) {
                    section("Playback", rows: [
                        ("Play / pause", "Space / F8"),
                        ("Seek backward / forward 10s", "← / →"),
                        ("Seek backward / forward 5s", "⇧ ← / ⇧ →"),
                        ("Volume up / down", "↑ / ↓"),
                        ("Mute / unmute", "M"),
                        ("Jump to time", "⌘ J"),
                        ("Skip intro or outro", "I"),
                        ("Previous / next frame", ", / ."),
                        ("Previous / next chapter", "⌥ ← / →")
                    ])
                    section("Files", rows: [
                        ("Open media", "⌘ O"),
                        ("Playback history", "⇧ ⌘ H"),
                        ("Episode sidebar", "⌘ E"),
                        ("Previous / next file", "P / N · F7 / F9"),
                        ("Show in Finder", "⌘ R"),
                        ("Close window", "⌘ W")
                    ])
                    section("Bookmarks", rows: [
                        ("Bookmark current time", "B"),
                        ("Bookmark a time", "⌘ B"),
                        ("Remove nearest bookmark", "⇧ B"),
                        ("Previous / next bookmark", "⇧ P / ⇧ N")
                    ])
                }
                VStack(alignment: .leading, spacing: 24) {
                    section("Audio & subtitles", rows: [
                        ("Next audio track", "A"),
                        ("Next subtitle track / Off", "S"),
                        ("Open subtitle file", "⇧ ⌘ O"),
                        ("Subtitle timing panel", "⌥ ⌘ S"),
                        ("Visual subtitle sync", "⌘ S"),
                        ("Subtitles earlier / later", "[ / ]"),
                        ("Audio earlier / later", "⇧ [ / ]")
                    ])
                    section("Clip export", rows: [
                        ("Mark clip start / end", "⌥ [ / ⌥ ]"),
                        ("Export clip", "⌥ ⌘ E")
                    ])
                    section("Window & app", rows: [
                        ("Picture in picture", "⌥ ⌘ P"),
                        ("Toggle fullscreen", "⌘ F / F"),
                        ("Exit fullscreen / PiP", "Esc"),
                        ("Settings", "⌘ ,"),
                        ("Keyboard shortcuts", "⌘ /"),
                        ("Quit Player", "⌘ Q")
                    ])
                }
            }
            Divider()
            HStack {
                Text("Timing adjustments are 0.1 seconds.").font(.body).foregroundStyle(.secondary)
                Spacer()
                Button("Done") { model.showShortcuts = false }.keyboardShortcut(.cancelAction)
            }
        }
        .padding(28).frame(width: 760)
        .background(preferences.surface).tint(preferences.accentColor).preferredColorScheme(preferences.colorScheme)
    }

    private func section(_ title: String, rows: [(String, String)]) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            Text(title).font(.system(size: 13, weight: .semibold)).foregroundStyle(preferences.accentColor)
                .padding(.bottom, 2)
            ForEach(rows.indices, id: \.self) { index in
                HStack(spacing: 8) {
                    Text(rows[index].0).font(.system(size: 13))
                    Spacer(minLength: 4)
                    Text(rows[index].1).font(.system(size: 12, weight: .medium, design: .monospaced))
                        .padding(.horizontal, 7).padding(.vertical, 4)
                        .background(Color.primary.opacity(0.06), in: RoundedRectangle(cornerRadius: 5))
                }
            }
        }.frame(maxWidth: .infinity, alignment: .topLeading)
    }
}
