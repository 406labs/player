import SwiftUI

struct EpisodePreferencesView: View {
    @ObservedObject private var preferences = PlayerPreferences.shared
    private let refresh = Timer.publish(every: 5, on: .main, in: .common).autoconnect()
    var body: some View {
        SettingsSection(title: "Intros and outros") {
            VStack(alignment: .leading, spacing: 14) {
                Toggle("Automatically skip intros", isOn: $preferences.autoSkipIntros)
                Toggle("Automatically skip outros", isOn: $preferences.autoSkipOutros)
                Text("Skip detected intros and outros. Seek back to watch a skipped segment.")
                    .foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                Divider()
                Picker("Fingerprint storage limit", selection: $preferences.fingerprintStorageMB) {
                    ForEach(PlayerPreferences.fingerprintStorageOptions, id: \.self) { value in
                        Text(value == 0 ? "Don't save" : "\(value) MB").tag(value)
                    }
                }
                HStack {
                    Text("Used: \(ByteCountFormatter.string(fromByteCount: Int64(preferences.fingerprintStorageBytes), countStyle: .file))")
                        .foregroundStyle(.secondary).monospacedDigit()
                    Spacer()
                    Button("Clear stored fingerprints") { preferences.refreshFingerprintStorage(clear: true) }
                        .disabled(preferences.updatingFingerprintStorage || preferences.fingerprintStorageBytes == 0)
                }
                Text(preferences.fingerprintStorageMB == 0
                     ? "Fingerprints aren’t saved. Detection still works with nearby episodes or chapter markers."
                     : "Save fingerprints to recognize intros and outros. Least recently used data is removed when the cache is full.")
                    .foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }.frame(maxWidth: .infinity, alignment: .leading)
        }
        .onAppear { preferences.refreshFingerprintStorage() }
        .onReceive(refresh) { _ in
            if !preferences.updatingFingerprintStorage { preferences.refreshFingerprintStorage() }
        }
    }
}
