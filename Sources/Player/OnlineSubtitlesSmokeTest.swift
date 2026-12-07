import SwiftUI
import PlayerCore
import PlayerPresentation

private final class RejectedSubtitleSession: URLProtocol, @unchecked Sendable {
    override class func canInit(with request: URLRequest) -> Bool { true }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }
    override func startLoading() {
        let signingIn = request.url?.lastPathComponent == "login"
        client?.urlProtocol(self, didReceive: HTTPURLResponse(url: request.url!, statusCode: signingIn ? 200 : 401,
            httpVersion: nil, headerFields: nil)!, cacheStoragePolicy: .notAllowed)
        client?.urlProtocol(self, didLoad: signingIn ? Data(#"{"token":"new-token"}"#.utf8) : Data())
        client?.urlProtocolDidFinishLoading(self)
    }
    override func stopLoading() {}
}

private final class SettingsCloseProbe: NSObject, NSWindowDelegate {
    var closeRequests = 0
    func windowShouldClose(_ sender: NSWindow) -> Bool { closeRequests += 1; return true }
}

// Explicit synthetic-fixture test, following the app's existing smoke-test harness.
@MainActor
func runOnlineSubtitlesSmokeTest(model: PlayerModel) {
    model.volume = 0
    Task { @MainActor in
        func settle() async { try? await Task.sleep(nanoseconds: 200_000_000) }
        for _ in 0..<40 { if model.loaded { break }; await settle() }
        var checks = ["mediaLoaded": model.loaded]
        checks.merge(await finderCommentRecoveryChecks(model: model)) { _, new in new }
        checks.merge(credentialStoreChecks()) { _, new in new }
        checks.merge(skinPreferenceChecks()) { _, new in new }
        checks.merge(await captureAppearanceTransitions(model: model)) { _, new in new }
        checks.merge(controllerPreferenceChecks()) { _, new in new }
        checks.merge(await captureControllerLayouts(model: model)) { _, new in new }
        guard let media = model.media else { NSApp.terminate(nil); return }
        if !model.paused { model.togglePause() }
        let firstSession = model.mediaSession
        model.showOnlineSubtitles = true
        checks["searchPresentationRequested"] = model.showOnlineSubtitles

        let suite = SmokeDefaults.suite("online-settings-test.\(UUID().uuidString)")
        let defaults = UserDefaults(suiteName: suite)!
        defer { defaults.removePersistentDomain(forName: suite) }
        let preferences = PlayerPreferences(defaults: defaults)
        checks["finderTagDefaultsToBlue"] = preferences.finderTagColor == .blue
        preferences.finderTagColor = .orange
        checks["finderTagColorPersists"] = PlayerPreferences(defaults: defaults).finderTagColor == .orange
        do {
            let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
            try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
            defer { try? FileManager.default.removeItem(at: directory) }
            let file = directory.appendingPathComponent("fixture.mkv")
            try Data().write(to: file)
            let tracking = FinderTracking()
            _ = tracking.configure(tags: true, comments: false, color: .orange)
            tracking.markOpened(file)
            await withCheckedContinuation { continuation in tracking.flush { continuation.resume() } }
            checks["finderTrackingUsesSelectedColor"] = try FinderTags.read(file) == ["last-seen\n7"]
            let changed = tracking.configure(tags: true, comments: false, color: .green)
            checks["finderColorChangeRequestsCurrentFileUpdate"] = changed.tags
            if changed.tags { tracking.markOpened(file) }
            await withCheckedContinuation { continuation in tracking.flush { continuation.resume() } }
            checks["finderTrackingRecolorsCurrentFile"] = try FinderTags.read(file) == ["last-seen\n2"]
            _ = tracking.configure(tags: false, comments: false, color: .red)
            tracking.markOpened(file)
            await withCheckedContinuation { continuation in tracking.flush { continuation.resume() } }
            checks["disabledFinderTrackingPreservesColor"] = try FinderTags.read(file) == ["last-seen\n2"]
        } catch { checks["finderTrackingColorChanges"] = false }
        let settings = OpenSubtitlesSettings(defaults: defaults)
        checks["subtitleStorageDefaultsToAppFolder"] = !settings.saveBesideMedia
        settings.saveBesideMedia = true
        checks["subtitleStorageChoicePersists"] = OpenSubtitlesSettings(defaults: defaults).saveBesideMedia
        settings.language = "es"
        let restored = OpenSubtitlesSettings(defaults: UserDefaults(suiteName: suite)!)
        let search = SubtitleSearchModel(media: media, mediaSession: firstSession, settings: restored)
        checks["searchStartsWithSavedSpanish"] = restored.language == "es" && search.language == "es"
        search.language = "en"
        checks["searchOverridePreservesDefault"] = restored.language == "es"
            && SubtitleSearchModel(media: media, mediaSession: firstSession, settings: restored).language == "es"
        let fixture = Data(#"{"apiKey":"synthetic-key","login":{"token":"synthetic-token"},"username":"Demo account"}"#.utf8)
        do {
            let configuration = URLSessionConfiguration.ephemeral
            configuration.protocolClasses = [RejectedSubtitleSession.self]
            let session = URLSession(configuration: configuration)
            defer { session.invalidateAndCancel() }
            let storage = MemoryCredentialStorage(); storage.data = fixture
            let rejectedSettings = OpenSubtitlesSettings(defaults: defaults, store: AppCredentialStore(storage: storage), session: session)
            let oldClient = rejectedSettings.client()
            do {
                _ = try await rejectedSettings.client().search(media: media, query: "fixture", language: "en", useHash: false)
                checks["rejectedSessionReportsFailure"] = false
            } catch { checks["rejectedSessionReportsFailure"] = true }
            checks["rejectedSessionRevealsSignInWithoutSignOut"] = !rejectedSettings.signedIn
                && rejectedSettings.needsSignIn && rejectedSettings.configured && rejectedSettings.username == "Demo account"
            let reopened = OpenSubtitlesSettings(defaults: defaults, store: AppCredentialStore(storage: storage), session: session)
            checks["rejectedSessionStaysClearedAfterRelaunch"] = reopened.needsSignIn && reopened.configured
                && reopened.username == "Demo account"
            rejectedSettings.password = "synthetic-password"
            await rejectedSettings.signIn()
            checks["signInAgainRecoversWithoutSignOut"] = rejectedSettings.signedIn && !rejectedSettings.needsSignIn
                && rejectedSettings.password.isEmpty && rejectedSettings.message == nil
            _ = try? await oldClient.search(media: media, query: "fixture", language: "en", useHash: false)
            checks["oldRejectionPreservesNewLogin"] = rejectedSettings.signedIn && !rejectedSettings.needsSignIn
            try rejectedSettings.restoreCredentials(Data(#"{"apiKey":"replacement-key","login":{"token":"synthetic-token"},"username":"Demo account"}"#.utf8))
            _ = try? await oldClient.search(media: media, query: "fixture", language: "en", useHash: false)
            checks["oldRejectionPreservesNewKey"] = rejectedSettings.signedIn
            storage.denyWrite = true
            _ = try? await rejectedSettings.client().search(media: media, query: "fixture", language: "en", useHash: false)
            checks["keychainFailureStillAllowsSessionRecovery"] = rejectedSettings.needsSignIn && rejectedSettings.configured
                && rejectedSettings.message?.contains("Keychain") == true
        } catch { checks["rejectedSessionRecovery"] = false }
        do {
            try settings.restoreCredentials(fixture)
            checks["savedCredentialsNeverPopulateKeyInput"] = settings.configured && settings.signedIn
                && settings.apiKeyDraft.isEmpty && !settings.showsAPIKeyInput && settings.accountName == "Demo account"
            settings.changeKey()
            checks["changingKeyStartsBlank"] = settings.showsAPIKeyInput && settings.apiKeyDraft.isEmpty
            settings.apiKeyDraft = "discard-me"; settings.cancelKeyChange()
            checks["cancelKeepsExistingCredentials"] = settings.signedIn && settings.configured && settings.apiKeyDraft.isEmpty
            settings.signOut()
            checks["signOutKeepsKey"] = !settings.signedIn && settings.configured
            try settings.restoreCredentials(fixture)
            settings.changeKey(); settings.apiKeyDraft = "replacement-key"; settings.saveKey()
            checks["replacementKeyClearsLoginAndDraft"] = settings.configured && !settings.signedIn
                && settings.apiKeyDraft.isEmpty && !settings.showsAPIKeyInput
            settings.removeKey()
            checks["removalRestoresEmptyKeyInput"] = !settings.configured && !settings.signedIn
                && settings.apiKeyDraft.isEmpty && settings.showsAPIKeyInput
        } catch { checks["credentialStateTransitions"] = false }

        func capture<V: View>(_ view: V, name: String, size: NSSize) {
            let host = NSHostingView(rootView: view)
            host.appearance = PlayerPreferences.shared.nativeAppearance
            host.frame = NSRect(origin: .zero, size: size)
            host.layoutSubtreeIfNeeded()
            host.effectiveAppearance.performAsCurrentDrawingAppearance {
                if let bitmap = host.bitmapImageRepForCachingDisplay(in: host.bounds) {
                    host.cacheDisplay(in: host.bounds, to: bitmap)
                    try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: "/tmp/player-\(name).png"))
                }
            }
        }
        OpenSubtitlesSettings.shared.language = "es"
        capture(SubtitleSearchView(player: model, media: media)
            .background(PlayerPreferences.shared.surface).preferredColorScheme(PlayerPreferences.shared.colorScheme),
                name: "online-search", size: NSSize(width: 680, height: 510))
        capture(PreferencesView(tab: "integrations", integration: "opensubtitles"), name: "online-settings", size: PreferencesView.windowSize)
        try? OpenSubtitlesSettings.shared.restoreCredentials(fixture)
        capture(PreferencesView(tab: "integrations", integration: "opensubtitles"), name: "online-settings-signed-in", size: PreferencesView.windowSize)
        capture(OpenSubtitlesLimitsHelp().background(PlayerPreferences.shared.surface)
            .preferredColorScheme(PlayerPreferences.shared.colorScheme), name: "online-limits-help", size: NSSize(width: 400, height: 640))
        capture(PreferencesView(tab: "appearance"), name: "appearance-settings", size: PreferencesView.windowSize)
        let appearancePreferences = PlayerPreferences.shared
        appearancePreferences.appearance = "Light"
        var rose = appearancePreferences.draftTheme()
        rose.name = "Rose"
        rose.light = ThemePalette(accent: "FF0033", background: "F0EBFA")
        rose.dark = ThemePalette(accent: "FF6688", background: "23191F")
        appearancePreferences.saveTheme(rose)
        capture(PreferencesView(tab: "appearance"), name: "appearance-custom-skin", size: PreferencesView.windowSize)
        appearancePreferences.deleteTheme(id: rose.id); appearancePreferences.reset()
        capture(PreferencesView(tab: "playback"), name: "playback-settings", size: PreferencesView.windowSize)
        capture(PreferencesView(tab: "subtitles"), name: "subtitle-settings", size: PreferencesView.windowSize)
        capture(PreferencesView(tab: "integrations"), name: "finder-settings", size: PreferencesView.windowSize)
        capture(ShortcutSheet(model: model), name: "shortcuts", size: NSSize(width: 760, height: 640))
        capture(JumpToTimeView(model: model).background(PlayerPreferences.shared.surface)
            .preferredColorScheme(PlayerPreferences.shared.colorScheme), name: "jump-to-time", size: NSSize(width: 360, height: 200))
        model.onOpenOpenSubtitlesSettings?()
        let settingsWindow = NSApp.windows.first { $0.title == "Settings" }
        checks["settingsShortcutUsesMainSettingsWindow"] = settingsWindow?.contentView is NSHostingView<PreferencesView>
        model.onOpenOpenSubtitlesSettings?()
        checks["settingsShortcutReusesWindow"] = settingsWindow != nil && NSApp.windows.filter { $0.title == "Settings" }.count == 1
        checks["settingsHasLargerDefaultHeight"] = (settingsWindow?.contentView?.bounds.height ?? 0) >= 620
        if let view = settingsWindow?.contentView {
            view.layoutSubtreeIfNeeded()
            if let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                view.cacheDisplay(in: view.bounds, to: bitmap)
                try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: "/tmp/player-online-settings-shortcut.png"))
            }
        }
        if let settingsWindow = settingsWindow as? SettingsWindow,
           let escape = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: [], timestamp: 0,
                                         windowNumber: settingsWindow.windowNumber, context: nil,
                                         characters: "\u{1b}", charactersIgnoringModifiers: "\u{1b}", isARepeat: false, keyCode: 53) {
            let probe = SettingsCloseProbe()
            settingsWindow.delegate = probe
            settingsWindow.sendEvent(escape)
            checks["escapeClosesSettingsOnly"] = probe.closeRequests == 1 && model.showOnlineSubtitles
            settingsWindow.delegate = nil
        } else { checks["escapeClosesSettingsOnly"] = false }
        model.open(media)
        checks["sameFileReopenInvalidatesSearch"] = model.mediaSession != firstSession && !model.showOnlineSubtitles
        for _ in 0..<40 { if model.loaded { break }; await settle() }
        let external = media.deletingLastPathComponent().appendingPathComponent("subtitles.srt")
        checks["downloadedFileLoadsThroughExistingPath"] = model.addSubtitle(external)
        for _ in 0..<20 { if !model.cues.isEmpty && model.selectedTrack?.externalFile != nil { break }; await settle() }
        checks["externalTranscriptAvailable"] = model.cues.count == 3 && model.selectedTrack?.externalFile == external.path
        capture(SubtitleTranscriptView(rows: model.transcriptRows, activeIDs: model.activeCueIDs,
            currentID: model.currentCueID, selectedID: model.selectedCueID, sourceID: "typography-fixture",
            search: "", emptyMessage: "No subtitles", select: { _ in }, seek: { _ in })
            .padding(16).background(PlayerPreferences.shared.surface).preferredColorScheme(PlayerPreferences.shared.colorScheme),
            name: "transcript", size: NSSize(width: 320, height: 450))
        model.nudge(0.7)
        model.open(media)
        for _ in 0..<40 { if model.loaded && model.selectedTrack?.externalFile != nil { break }; await settle() }
        checks["externalSelectionAndTimingRestored"] = model.selectedTrack?.externalFile == external.path && abs(model.sync.offset - 0.7) < 0.001
        let lastSession = model.mediaSession
        model.showOnlineSubtitles = true
        model.showHistory()
        capture(HistoryView(model: model).preferredColorScheme(PlayerPreferences.shared.colorScheme),
            name: "history-typography", size: NSSize(width: 900, height: 600))
        checks["returningHomeInvalidatesSearch"] = model.mediaSession != lastSession && !model.showOnlineSubtitles
        checks["noWindowsShown"] = NSApp.windows.allSatisfy { !$0.isVisible }
        if let path = ProcessInfo.processInfo.environment["PLAYER_SMOKE_OUTPUT"],
           let data = try? JSONSerialization.data(withJSONObject: ["onlineSubtitleChecks": checks], options: [.prettyPrinted, .sortedKeys]) {
            try? data.write(to: URL(fileURLWithPath: path))
        }
        NSApp.terminate(nil)
    }
}
