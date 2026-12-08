import Foundation
import PlayerPresentation

/// Exercise real child-process failures without automating Finder or touching media metadata.
@MainActor
func finderCommentRecoveryChecks(model: PlayerModel) async -> [String: Bool] {
    var checks: [String: Bool] = [:]
    let originalNotice = model.notice
    defer { model.notice = originalNotice }
    var response = "echo 'Finder got an error: AppleEvent timed out. (-1712)' >&2; exit 1"
    var launches = 0
    let tracking = FinderTracking(commentTimeout: 0.2) { _, _, _ in
        launches += 1
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/bin/sh")
        process.arguments = ["-c", response]
        return process
    }
    tracking.onError = model.fileManagerProgress.onError
    tracking.onErrorResolved = model.fileManagerProgress.onErrorResolved
    let media = URL(fileURLWithPath: "/tmp/player-finder-synthetic.mkv")
    func drain() async {
        await withCheckedContinuation { continuation in tracking.flush { continuation.resume() } }
        // flush and error delivery use different main-run-loop scheduling APIs.
        try? await Task.sleep(nanoseconds: 50_000_000)
    }
    func save(_ position: Double) async {
        tracking.saveProgress(media: media, position: position, duration: 100)
        await drain()
    }
    _ = tracking.configure(tags: false, comments: true)
    model.notice = nil
    await save(12)
    checks["finderFailureShowsWarning"] = model.notice?.contains("Could not save the Finder comment") == true
    response = "exit 0"
    await save(12)
    checks["finderRecoveryClearsStaleWarning"] = model.notice == nil
    let successfulLaunches = launches
    await save(12)
    checks["finderSuccessfulPercentageIsDeduplicated"] = launches == successfulLaunches

    response = "exit 1"
    await save(13)
    model.notice = "Unrelated playback error"
    response = "exit 0"
    await save(13)
    checks["finderRecoveryPreservesOtherWarnings"] = model.notice == "Unrelated playback error"

    response = "exec /bin/sleep 2"
    await save(14)
    checks["finderProcessTimeoutShowsWarning"] = model.notice?.contains("Could not save the Finder comment") == true
    response = "exit 0"
    await save(14)
    checks["finderProcessTimeoutCanRecover"] = model.notice == nil

    response = "echo 'Not authorized to send Apple events to Finder. (-1743)' >&2; exit 1"
    await save(15)
    checks["finderPermissionDenialShowsSettingsGuidance"] = model.notice?.contains("Automation") == true
    let deniedLaunches = launches
    await save(15)
    checks["finderPermissionDenialDoesNotKeepPrompting"] = launches == deniedLaunches
    _ = tracking.configure(tags: false, comments: false)
    await drain()
    checks["disablingFinderCommentsClearsTheirWarning"] = model.notice == nil
    response = "exit 0"
    _ = tracking.configure(tags: false, comments: true)
    await save(15)
    checks["reenablingFinderCommentsRetriesDeniedWrite"] = launches == deniedLaunches + 1 && model.notice == nil
    return checks
}
