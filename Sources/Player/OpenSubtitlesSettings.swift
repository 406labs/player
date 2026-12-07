import SwiftUI
import PlayerCore
import PlayerPresentation

@MainActor
final class OpenSubtitlesSettings: ObservableObject {
    static let shared = OpenSubtitlesSettings()
    @Published var apiKeyDraft = ""
    @Published private(set) var editingAPIKey = false
    @Published var username = ""
    @Published var password = ""
    @Published private(set) var accountName = ""
    @Published private(set) var busy = false
    @Published var message: String?
    @Published var language: String {
        didSet { defaults.set(language, forKey: "openSubtitlesLanguage") }
    }
    @Published var saveBesideMedia: Bool {
        didSet { defaults.set(saveBesideMedia, forKey: "openSubtitlesSaveBesideMedia") }
    }
    private let defaults: UserDefaults
    @Published private var credentials = Credentials(apiKey: "", login: nil, username: "")
    private typealias Credentials = OpenSubtitlesCredentials
    private let store: AppCredentialStore?
    private let session: URLSession?
    static let languages = [("en", "English"), ("es", "Spanish"), ("fr", "French"), ("de", "German"),
                            ("it", "Italian"), ("pt-br", "Portuguese (Brazil)"), ("pt-pt", "Portuguese (Portugal)"),
                            ("ar", "Arabic"), ("ja", "Japanese"), ("ko", "Korean"), ("zh-cn", "Chinese (simplified)"),
                            ("zh-tw", "Chinese (traditional)"), ("nl", "Dutch"), ("pl", "Polish"), ("ru", "Russian"), ("tr", "Turkish")]
    var configured: Bool { !credentials.apiKey.isEmpty }
    var signedIn: Bool { credentials.login != nil }
    var needsSignIn: Bool { !signedIn && !credentials.username.isEmpty }
    var showsAPIKeyInput: Bool { !configured || editingAPIKey }

    init(defaults: UserDefaults? = nil, store: AppCredentialStore? = nil, session: URLSession? = nil) {
        let testing = CommandLine.arguments.contains("--smoke-test")
        self.defaults = defaults ?? (testing ? UserDefaults(suiteName: SmokeDefaults.shared)! : .standard)
        self.store = store ?? (testing ? nil : .shared)
        self.session = session
        language = self.defaults.string(forKey: "openSubtitlesLanguage") ?? "en"
        saveBesideMedia = self.defaults.bool(forKey: "openSubtitlesSaveBesideMedia")
        // Synthetic tests use only injected stores, never the user's Keychain.
        do {
            if let store = self.store { apply(try store.load().openSubtitles) }
        } catch { message = error.localizedDescription }
    }

    private func apply(_ value: Credentials) {
        credentials = value
        accountName = value.username; username = value.username
        apiKeyDraft = ""; editingAPIKey = false
    }

    func restoreCredentials(_ data: Data) throws {
        apply(try AppCredentials.decode(data).openSubtitles)
    }

    func changeKey() { apiKeyDraft = ""; editingAPIKey = true; message = nil }
    func cancelKeyChange() { apiKeyDraft = ""; editingAPIKey = false }

    private func persist(_ value: Credentials) throws {
        try store?.saveOpenSubtitles(value)
        apply(value)
    }
    func saveKey() {
        do {
            let key = apiKeyDraft.trimmingCharacters(in: .whitespacesAndNewlines)
            guard !key.isEmpty else { message = "Enter an API key to save it."; return }
            try persist(Credentials(apiKey: key, login: key == credentials.apiKey ? credentials.login : nil,
                                    username: key == credentials.apiKey ? credentials.username : ""))
            apiKeyDraft = ""; editingAPIKey = false
            message = "API key saved."
        } catch { message = error.localizedDescription }
    }
    func removeKey() {
        do {
            try persist(Credentials(apiKey: "", login: nil, username: ""))
            apiKeyDraft = ""; editingAPIKey = false; password = ""
            message = "API key removed."
        } catch { message = error.localizedDescription }
    }
    func client() -> OpenSubtitlesClient {
        let key = credentials.apiKey, token = credentials.login?.token
        return OpenSubtitlesClient(apiKey: key, login: credentials.login, session: session) { [weak self] in
            await self?.authenticationRejected(apiKey: key, token: token)
        }
    }
    private func authenticationRejected(apiKey: String, token: String?) {
        guard let token, credentials.apiKey == apiKey, credentials.login?.token == token else { return }
        let value = Credentials(apiKey: credentials.apiKey, login: nil, username: credentials.username)
        message = "OpenSubtitles rejected your session. Sign in again to use your account."
        do { try persist(value) }
        catch {
            // Even if Keychain is unavailable, stop using the rejected token in this session.
            apply(value)
            message = "OpenSubtitles rejected your session. \(error.localizedDescription) Sign in again to use your account."
        }
        password = ""
    }
    func signIn() async {
        guard !busy else { return }
        busy = true; message = nil
        defer { busy = false; password = "" }
        do {
            let name = username.trimmingCharacters(in: .whitespacesAndNewlines)
            let result = try await OpenSubtitlesClient(apiKey: credentials.apiKey, session: session).signIn(username: name, password: password)
            try Task.checkCancellation()
            try persist(Credentials(apiKey: credentials.apiKey, login: result, username: name))
            message = nil
        } catch { message = error.localizedDescription }
    }
    func signOut() {
        do {
            try persist(Credentials(apiKey: credentials.apiKey, login: nil, username: ""))
            password = ""; message = "Signed out. Downloads now use the anonymous allowance."
        } catch { message = error.localizedDescription }
    }
}

struct OpenSubtitlesLanguagePicker: View {
    @Binding var language: String
    var title = "Language"
    var body: some View {
        Picker(title, selection: $language) {
            ForEach(OpenSubtitlesSettings.languages, id: \.0) { Text($0.1).tag($0.0) }
        }
    }
}

struct OpenSubtitlesSettingsView: View {
    @ObservedObject var settings = OpenSubtitlesSettings.shared
    private let task = State<Task<Void, Never>?>(initialValue: nil)
    private let showLimits = State<Bool>(initialValue: false)
    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("OpenSubtitles").font(.title2.weight(.semibold))
            Text("Find and download subtitles for the video you’re watching.").font(.body)
            OpenSubtitlesLanguagePicker(language: $settings.language, title: "Default language")
            Toggle("Save downloaded subtitles beside the media file", isOn: $settings.saveBesideMedia)
            Text("Also available in the download panel. Existing files are kept; Player retains a local copy for reuse.")
                .font(.callout).foregroundStyle(.secondary)
            GroupBox {
                VStack(alignment: .leading, spacing: 14) {
                    credentialControls
                }.frame(maxWidth: .infinity, alignment: .leading)
            } label: {
                HStack(spacing: 6) {
                    Text("Credentials")
                    Button { showLimits.wrappedValue = true } label: {
                        Image(systemName: "questionmark.circle").padding(3)
                    }
                    .buttonStyle(.plain)
                    .help("How API keys, login, and download limits work")
                    .accessibilityLabel("About OpenSubtitles limits")
                    .popover(isPresented: showLimits.projectedValue, arrowEdge: .bottom) {
                        OpenSubtitlesLimitsHelp()
                    }
                }
            }
            Text("API keys and login tokens are stored in macOS Keychain. Passwords are not saved. Searches send a file fingerprint and/or your search text to OpenSubtitles; videos stay on your Mac.")
                .font(.body).foregroundStyle(.secondary)
            Spacer(minLength: 0)
        }
        .textFieldStyle(.roundedBorder)
        .disabled(settings.busy)
        .onDisappear { task.wrappedValue?.cancel(); settings.password = ""; settings.cancelKeyChange() }
    }

    @ViewBuilder private var credentialControls: some View {
            if settings.showsAPIKeyInput {
                HStack {
                    SecureField("Application API key", text: $settings.apiKeyDraft)
                    Button("Save key") { settings.saveKey() }
                        .disabled(settings.apiKeyDraft.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
                    if settings.configured { Button("Cancel") { settings.cancelKeyChange() } }
                }
                Link("Get an API key from OpenSubtitles…", destination: URL(string: "https://www.opensubtitles.com/consumers")!)
                    .foregroundStyle(Color(nsColor: .linkColor))
            } else {
                HStack {
                    Label("API key saved", systemImage: "checkmark.circle")
                    Spacer()
                    Button("Change API key…") { settings.changeKey() }
                    Button("Remove") { settings.removeKey() }
                }
            }
            if settings.signedIn {
                HStack {
                    Text("Signed in as \(settings.accountName)")
                    Spacer()
                    Button("Sign out") { settings.signOut() }
                }
            } else {
                Text(settings.needsSignIn ? "Sign in again to use your account’s download allowance." : "Optional account login increases your download allowance.")
                    .font(.body).foregroundStyle(.secondary)
                TextField("OpenSubtitles username", text: $settings.username)
                SecureField("Password", text: $settings.password)
                HStack {
                    Button(settings.busy ? "Signing in…" : (settings.needsSignIn ? "Sign in again" : "Sign in")) {
                        task.wrappedValue = Task { await settings.signIn() }
                    }.disabled(!settings.configured || settings.editingAPIKey || settings.username.isEmpty || settings.password.isEmpty)
                    if !settings.configured || settings.editingAPIKey { Text("Save your API key first.").font(.body) }
                    if settings.needsSignIn { Button("Continue without account") { settings.signOut() } }
                }
            }
            if let message = settings.message { Text(message).font(.body).textSelection(.enabled) }
    }
}

struct OpenSubtitlesLimitsHelp: View {
    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("OpenSubtitles limits").font(.headline)
            Text("The API key identifies Player to OpenSubtitles and is required for searches and downloads. Signing in adds your account’s download allowance; you still need the API key.")
            VStack(alignment: .leading, spacing: 6) {
                Text("Daily downloads").fontWeight(.semibold)
                Text("OpenSubtitles currently lists up to 5 downloads per day without login, or up to 20 with a free account. VIP accounts have higher limits. Signing in uses your account’s allowance instead of adding the two together.")
                Text("Limits can change. Player shows the remaining allowance and reset time returned by OpenSubtitles after a download.")
            }
            VStack(alignment: .leading, spacing: 6) {
                Text("What counts?").fontWeight(.semibold)
                Text("Searching does not spend your download allowance. Requesting a download link does, even if the file download later fails. Reusing a subtitle already saved by Player does not request another link.")
            }
            VStack(alignment: .leading, spacing: 6) {
                Text("Too many requests").fontWeight(.semibold)
                Text("OpenSubtitles also limits how quickly requests arrive. If you hit that limit, wait briefly and try again. If your daily allowance runs out, wait until its reset time.")
            }
            HStack {
                Link("Download allowances", destination: URL(string: "https://opensubtitles.tawk.help/article/about-the-api")!)
                Spacer()
                Link("API details", destination: URL(string: "https://ai.opensubtitles.com/api-docs")!)
            }.foregroundStyle(Color(nsColor: .linkColor))
        }
        .font(.body).fixedSize(horizontal: false, vertical: true)
        .padding(20).frame(width: 400)
    }
}
