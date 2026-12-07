import SwiftUI
import PlayerCore
import PlayerPresentation

struct TVmazeSettingsView: View {
    @ObservedObject var preferences: PlayerPreferences
    private let cacheBytes = State<Int?>(initialValue: nil)
    private let confirmReset = State(initialValue: false)

    init(preferences: PlayerPreferences = .shared) { self.preferences = preferences }

    var body: some View {
        VStack(alignment: .leading, spacing: 20) {
            Text("TVmaze").font(.title2.weight(.semibold))
            Text("Player looks series up on [TVmaze](https://www.tvmaze.com/) by the show name in your file or folder name. Nothing is sent until you turn a feature on, and nothing but that name, season, and episode leaves your Mac.")
                .font(.body).foregroundStyle(.secondary)

            SettingsSection(title: "History cards") {
                VStack(alignment: .leading, spacing: 18) {
                    option("Show series posters", $preferences.onlineHistoryThumbnails,
                           "Show the full series cover on each card. When it is off or no poster is found, the card shows a frame from the local file.")
                    option("Use high-resolution posters", $preferences.tvmazeHighResolutionPosters,
                           "Download the original poster for sharper covers on Retina displays. Uses more data and disk space.")
                        .disabled(!preferences.onlineHistoryThumbnails)
                    Divider()
                    option("Show episode titles and summaries", $preferences.tvmazeEpisodeDetails,
                           "Add the episode’s title and a short summary under the series name.")
                    option("Use episode stills", $preferences.tvmazeEpisodeStills,
                           "When a card has no series poster, show TVmaze’s picture of the episode instead of a video frame.")
                    Divider()
                    option("Show season progress", $preferences.tvmazeSeasonProgress,
                           "Show how many of a season’s aired episodes you have finished, such as “Season 2 · 6 of 10 watched”.")
                    option("Flag missing episodes", $preferences.tvmazeMissingEpisodes,
                           "List aired episodes missing from a folder, but only for seasons that have at least one file in it.")
                }.frame(maxWidth: .infinity, alignment: .leading)
            }

            SettingsSection(title: "Series details") {
                VStack(alignment: .leading, spacing: 18) {
                    option("Show series details", $preferences.tvmazeSeriesDetails,
                           "Add an info button to each card with the network, premiere year, status, rating, genres, and summary.")
                    option("Include cast", $preferences.tvmazeCast,
                           "List the main cast with photos. Choosing a person opens their TVmaze page.")
                        .disabled(!preferences.tvmazeSeriesDetails)
                }.frame(maxWidth: .infinity, alignment: .leading)
            }

            SettingsSection(title: "Playback") {
                option("Use TVmaze episode order for next and previous", $preferences.tvmazeEpisodeOrder,
                       "Go to the next episode by season and number instead of by file name. Handles files named only by episode title, files covering two episodes, and specials. Files TVmaze can’t identify keep name order.")
                    .frame(maxWidth: .infinity, alignment: .leading)
            }

            SettingsSection(title: "Subtitles") {
                option("Improve OpenSubtitles searches", $preferences.tvmazeSubtitleSearch,
                       "Search with the series’ official name and IMDb number so localized or oddly spelled file names still find subtitles.")
                    .frame(maxWidth: .infinity, alignment: .leading)
            }

            SettingsSection(title: "Matching") {
                VStack(alignment: .leading, spacing: 18) {
                    option("Match alternate and translated titles", $preferences.tvmazeAlternateTitles,
                           "Also recognize a series by its other names, such as a Spanish title. Costs one extra lookup for shows with no exact name match.")
                    Text("If Player picks the wrong series, choose **⋯ → Choose Show on TVmaze…** on its history card.")
                        .font(.body).foregroundStyle(.secondary)
                }.frame(maxWidth: .infinity, alignment: .leading)
            }

            SettingsSection(title: "Storage") {
                VStack(alignment: .leading, spacing: 10) {
                    Text("Series data and images are kept on this Mac so cards load instantly and work offline. Requests are paced to stay within TVmaze’s limits.")
                        .font(.body).foregroundStyle(.secondary)
                    HStack {
                        Text(cacheBytes.wrappedValue.map { "Cache: \(ByteCountFormatter.string(fromByteCount: Int64($0), countStyle: .file))" } ?? "Cache: …")
                            .monospacedDigit()
                        Spacer()
                        Button("Clear Cache") {
                            Task { await TVmazeService.shared.clearCache(); await refreshSize(); preferences.tvmazeMatchesChanged() }
                        }
                        Button("Reset Show Matches…") { confirmReset.wrappedValue = true }
                    }
                }.frame(maxWidth: .infinity, alignment: .leading)
            }
            Button("Turn off all TVmaze features") { preferences.resetTVmaze() }
        }
        .task { await refreshSize() }
        .confirmationDialog("Reset show matches?", isPresented: confirmReset.projectedValue) {
            Button("Reset Matches", role: .destructive) {
                Task { await TVmazeService.shared.resetMatches(); await refreshSize(); preferences.tvmazeMatchesChanged() }
            }
        } message: {
            Text("This forgets every series you chose by hand and clears the cache. Player will match series automatically again.")
        }
    }

    private func refreshSize() async { cacheBytes.wrappedValue = await TVmazeService.shared.cacheSize() }

    private func option(_ title: String, _ value: Binding<Bool>, _ explanation: String) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Toggle(title, isOn: value)
            Text(explanation).font(.body).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
        }
    }
}
