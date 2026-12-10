import CryptoKit
import Foundation
import Security

enum UpdateInstaller {
    private static let files = FileManager.default

    // This work runs off the main actor, including decompression and signature verification.
    static func stage(zip: URL, release: PlayerRelease.Download, target: URL) async throws -> URL {
        let attributes = try files.attributesOfItem(atPath: zip.path)
        guard (attributes[.size] as? NSNumber)?.intValue == release.size else {
            throw UpdateProblem("The download is incomplete. Try downloading it again.")
        }
        let handle = try FileHandle(forReadingFrom: zip)
        defer { try? handle.close() }
        var hash = SHA256()
        while let chunk = try handle.read(upToCount: 1 << 20), !chunk.isEmpty {
            try Task.checkCancellation()
            hash.update(data: chunk)
        }
        guard hash.finalize().map({ String(format: "%02x", $0) }).joined() == release.sha256 else {
            throw UpdateProblem("The download failed its integrity check. Try downloading it again.")
        }
        let directory = try files.url(for: .itemReplacementDirectory, in: .userDomainMask,
                                      appropriateFor: target, create: true)
        do {
            try run("/usr/bin/ditto", ["-x", "-k", zip.path, directory.path])
            try Task.checkCancellation()
            let candidate = directory.appendingPathComponent("Player.app")
            let info = try metadata(candidate)
            guard info["CFBundleIdentifier"] == "com.406labs.player",
                  info["CFBundleExecutable"] == "Player", info["CFBundleShortVersionString"] == release.version,
                  let minimum = info["LSMinimumSystemVersion"],
                  (try candidate.resourceValues(forKeys: [.isSymbolicLinkKey])).isSymbolicLink != true else {
                throw UpdateProblem("The downloaded app doesn’t match the published Player release.")
            }
            let os = ProcessInfo.processInfo.operatingSystemVersion
            let system = "\(os.majorVersion).\(os.minorVersion).\(os.patchVersion)"
            guard system.compare(minimum, options: .numeric) != .orderedAscending else {
                throw UpdateProblem("This update requires macOS \(minimum) or later.")
            }
            try run("/usr/bin/lipo", [candidate.appendingPathComponent("Contents/MacOS/Player").path,
                                      "-verify_arch", PlayerRelease.architecture])
            var signatureArguments = ["--verify", "--deep", "--strict"]
            if let team = try signingTeam(target) {
                signatureArguments += ["-R", "anchor apple generic and certificate leaf[subject.OU] = \"\(team)\""]
            }
            try run("/usr/bin/codesign", signatureArguments + [candidate.path])
            return directory
        } catch {
            try? files.removeItem(at: directory)
            throw error
        }
    }

    private static func signingTeam(_ app: URL) throws -> String? {
        var code: SecStaticCode?
        var info: CFDictionary?
        guard SecStaticCodeCreateWithPath(app as CFURL, [], &code) == errSecSuccess, let code,
              SecCodeCopySigningInformation(code, SecCSFlags(rawValue: kSecCSSigningInformation), &info) == errSecSuccess else {
            throw UpdateProblem("Player couldn’t verify the identity of the installed app.")
        }
        return (info as NSDictionary?)?[kSecCodeInfoTeamIdentifier] as? String
    }

    private static func metadata(_ app: URL) throws -> [String: String] {
        let data = try Data(contentsOf: app.appendingPathComponent("Contents/Info.plist"))
        let plist = try PropertyListSerialization.propertyList(from: data, format: nil) as? [String: Any]
        return plist?.compactMapValues { $0 as? String } ?? [:]
    }

    private static func run(_ path: String, _ arguments: [String]) throws {
        let process = Process(), output = Pipe()
        process.executableURL = URL(fileURLWithPath: path)
        process.arguments = arguments
        process.standardError = output
        try process.run()
        let diagnostics = output.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        guard process.terminationStatus == 0 else {
            let detail = String(decoding: diagnostics.prefix(512), as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines)
            throw UpdateProblem(detail.isEmpty ? "The downloaded Player app failed verification." : detail)
        }
    }

    // Exchange both bundles in one filesystem operation. The child waits for the normal
    // application shutdown (including saving playback) before launching the replacement.
    static func install(staged: URL, target: URL, runningVersion: String) throws -> FileHandle {
        let candidate = staged.appendingPathComponent("Player.app")
        // More than one copy of the process can be running from this location.
        // Lock the bundle and re-read the installed version before exchanging it.
        let descriptor = open(target.path, O_RDONLY | O_DIRECTORY | O_CLOEXEC)
        guard descriptor >= 0 else { throw UpdateProblem("Reopen Player from Applications and try again.") }
        defer { close(descriptor) }
        guard flock(descriptor, LOCK_EX | LOCK_NB) == 0 else {
            throw UpdateProblem("Another copy of Player is installing an update.")
        }
        let installed = try metadata(target), incoming = try metadata(candidate)
        guard target.pathExtension == "app", installed["CFBundleIdentifier"] == "com.406labs.player",
              let current = installed["CFBundleShortVersionString"], let next = incoming["CFBundleShortVersionString"],
              current == runningVersion,
              next != current else { throw UpdateProblem("Player changed on disk. Reopen it and check for updates again.") }

        let attributes = try files.attributesOfItem(atPath: candidate.path)
        guard let fileNumber = attributes[.systemFileNumber] as? NSNumber else {
            throw UpdateProblem("Player couldn’t identify the staged update.")
        }
        let signal = Pipe(), helper = Process()
        helper.executableURL = URL(fileURLWithPath: "/bin/sh")
        helper.arguments = ["-c", """
            /bin/cat >/dev/null
            [ "$(/usr/bin/stat -f %i "$1")" = "$3" ] || exit 0
            if /usr/bin/open -n "$1"; then
                /bin/rm -rf "$2"
            elif /bin/mv "$1" "$2/failed.app" && /bin/mv "$2/Player.app" "$1"; then
                /usr/bin/open -n "$1"
                /bin/rm -rf "$2"
            fi
            """, "player-relaunch", target.path, staged.path, fileNumber.stringValue]
        helper.standardInput = signal
        try helper.run()
        let writer = signal.fileHandleForWriting
        guard renamex_np(candidate.path, target.path, UInt32(RENAME_SWAP)) == 0 else {
            let code = errno
            try? writer.close()
            if [EACCES, EPERM, EROFS].contains(code) {
                throw UpdateProblem("Move Player to a writable Applications folder, reopen it, and try again.")
            }
            throw POSIXError(POSIXErrorCode(rawValue: code) ?? .EIO)
        }
        // EOF releases the helper. It will only reopen the exact bundle exchanged above.
        return writer
    }
}
