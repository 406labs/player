import AppKit

struct UpdateProblem: LocalizedError {
    let errorDescription: String?
    init(_ message: String) { errorDescription = message }
}

struct PlayerRelease: Decodable {
    let tag_name: String
    let draft: Bool
    let prerelease: Bool
    let assets: [Asset]

    struct Asset: Decodable {
        let name: String
        let digest: String?
        let size: Int
    }

    struct Download {
        let version: String
        let url: URL
        let sha256: String
        let size: Int
    }

    #if arch(arm64)
    static let architecture = "arm64"
    #else
    static let architecture = "x86_64"
    #endif

    func update(installed: String, architecture: String = Self.architecture) throws -> Download? {
        let version = String(tag_name.dropFirst())
        let installedParts = installed.split(separator: "-", maxSplits: 1)
        func numbers(_ value: String) -> [Int]? {
            let parts = value.components(separatedBy: ".")
            let values = parts.compactMap(Int.init)
            guard parts.count == 3, values.count == 3,
                  parts.allSatisfy({ $0.utf8.allSatisfy { (48...57).contains($0) } }) else { return nil }
            return values
        }
        guard !draft, !prerelease, tag_name.hasPrefix("v"), let latest = numbers(version),
              let base = installedParts.first, let current = numbers(String(base)) else {
            throw UpdateProblem("Player couldn’t compare the installed and published versions.")
        }
        guard current.lexicographicallyPrecedes(latest) || (current == latest && installedParts.count == 2) else { return nil }
        let name = "Player-\(version)-macOS-\(architecture).zip"
        guard let asset = assets.first(where: { $0.name == name }) else {
            throw UpdateProblem("Player \(version) has no macOS download for this Mac’s processor.")
        }
        guard let digest = asset.digest, digest.range(of: #"^sha256:[0-9a-f]{64}$"#, options: .regularExpression) != nil,
              asset.size > 0 else { throw UpdateProblem("The release is missing its download verification information.") }
        let url = URL(string: "https://github.com/406labs/player/releases/download/\(tag_name)/\(name)")!
        return Download(version: version, url: url, sha256: String(digest.dropFirst(7)), size: asset.size)
    }

    static func check(installed: String) async throws -> Download? {
        var request = URLRequest(url: URL(string: "https://api.github.com/repos/406labs/player/releases/latest")!,
                                 cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 30)
        request.setValue("application/vnd.github+json", forHTTPHeaderField: "Accept")
        let (data, response) = try await URLSession.shared.data(for: request)
        try requireSuccess(response)
        return try JSONDecoder().decode(Self.self, from: data).update(installed: installed)
    }

    static func requireSuccess(_ response: URLResponse) throws {
        guard let http = response as? HTTPURLResponse, http.statusCode == 200 else {
            throw UpdateProblem("GitHub couldn’t deliver the release. Check your connection and try again.")
        }
    }
}

@MainActor
final class PlayerUpdate: ObservableObject {
    enum Phase {
        case idle, checking, current, available(PlayerRelease.Download), downloading(Double),
             verifying, ready(String), failed(String)
    }
    @Published private(set) var phase = Phase.idle
    private var task: Task<Void, Never>?
    private var staged: URL?
    private var relaunchSignal: FileHandle?

    let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String
    let build = Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String

    func check() {
        guard task == nil, staged == nil, relaunchSignal == nil else { return }
        guard let version else {
            phase = .failed("Open the packaged Player.app to check for updates.")
            return
        }
        phase = .checking
        task = Task {
            defer { task = nil }
            do {
                let release = try await PlayerRelease.check(installed: version)
                try Task.checkCancellation()
                phase = release.map(Phase.available) ?? .current
            } catch { report(error) }
        }
    }

    func download(_ release: PlayerRelease.Download) {
        guard task == nil, staged == nil, relaunchSignal == nil else { return }
        phase = .downloading(0)
        task = Task {
            defer { task = nil }
            do {
                let progress = UpdateProgress(total: release.size) { value in
                    Task { @MainActor in
                        if case .downloading = self.phase { self.phase = .downloading(value) }
                    }
                }
                let (zip, response) = try await URLSession.shared.download(from: release.url, delegate: progress)
                defer { try? FileManager.default.removeItem(at: zip) }
                try PlayerRelease.requireSuccess(response)
                try Task.checkCancellation()
                phase = .verifying
                let folder = try await UpdateInstaller.stage(zip: zip, release: release, target: Bundle.main.bundleURL)
                if Task.isCancelled { try? FileManager.default.removeItem(at: folder); throw CancellationError() }
                staged = folder
                phase = .ready(release.version)
            } catch { report(error) }
        }
    }

    func install() {
        guard let staged, let version, relaunchSignal == nil else { return }
        do {
            relaunchSignal = try UpdateInstaller.install(staged: staged, target: Bundle.main.bundleURL, runningVersion: version)
            self.staged = nil // The relaunch process now owns the backup.
            NSApp.terminate(nil)
        } catch {
            discard()
            report(error)
        }
    }

    func discard() {
        task?.cancel()
        if let staged { try? FileManager.default.removeItem(at: staged); self.staged = nil }
        phase = .idle
    }

    private func report(_ error: Error) {
        phase = Task.isCancelled ? .idle : .failed(error.localizedDescription)
    }
}

private final class UpdateProgress: NSObject, URLSessionDownloadDelegate, @unchecked Sendable {
    let total: Int
    let report: @Sendable (Double) -> Void
    init(total: Int, report: @escaping @Sendable (Double) -> Void) {
        self.total = total
        self.report = report
    }
    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didFinishDownloadingTo location: URL) {}
    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didWriteData bytesWritten: Int64,
                    totalBytesWritten: Int64, totalBytesExpectedToWrite: Int64) {
        report(min(1, Double(totalBytesWritten) / Double(total)))
    }
}
