"""Rehearse an upgrade and rollback in a disposable directory."""

import argparse
import ctypes
import hashlib
import os
from pathlib import Path
import plistlib
import shutil
import signal
import subprocess
import sys
import tempfile
import zipfile


HERE = Path(__file__).resolve().parent
BETA = "0.1.0-beta.4"
RC = "1.0.0-rc.1"
MAC_STABLE = "0.4.0"
MAC_STABLE_SHA256 = "41398755831a85db5de3800e1fff2f4a3285eda1726a77792b10da14cd6bd63c"
NEXT = (HERE.parent / "VERSION.txt").read_text().strip()
# Pin both preview releases used in the 1.0 transition. Never run a
# downloaded binary based solely on a manifest from that same download.
BETA_PACKAGES = {
    "Linux-arm64.deb": "96d8dd76d47cbf50f0191e2f85bb7089ff8fa8d06e4bcdfcd590eac9a1780289",
    "Linux-x86_64.deb": "87ed4a700c5012e1d898bcbaee989c5eb45bd69b2a731e7e7b197e0c7780b6ee",
    "macOS-arm64.zip": "58e63c3e16db873e71bb21d68d398722f2621dfdb3e314d2c2d5c67f79ceae9a",
    "Windows-arm64.zip": "46bf2e3980b6709085d7ded94b5c338cae5cedde058435a4ae4f391591d7bc65",
    "Windows-x86_64.zip": "5c495db7c9fa0a8955371c0c7d9423cf9f0891fbf86f6db7f62b5e2146661253"
}
RC_PACKAGES = {
    "Linux-arm64.deb": "73aea7256ad6218e253a87c8f8fffb1b1febc2e862377853eb2343010339c5a9",
    "Linux-x86_64.deb": "a8ad7ed5ff6458080b2a617e80cf1497ae0c1661be08740a2ec43bcafe7e24dc",
    "macOS-arm64.zip": "18913f9f93d130e560dc8f0495f8912a16ca9fb9b1f903622d5f0888c1f8cfe9",
    "Windows-arm64.zip": "288b549503b892dd4575f5de875af8aa2d1096a810b45bad53172794ce2a14be",
    "Windows-x86_64.zip": "6d7e177ede6d70ee145e3ac649d5014e5f94722148ffeb670cd91ca8438b2bcf",
}
MAC_RC_SHA256 = "be8859fe2a96d68c6df615e46a88a24320c853df16ce43f491be93edec4810a8"


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(block)
    return sha.hexdigest()


def run(*args, timeout=180, **kwargs):
    return subprocess.run(args, check=True, timeout=timeout, **kwargs)


def check(executable, version):
    result = run(executable, "--headless", "--version", capture_output=True, text=True)
    if result.stdout.strip() != "PlayerQt " + version:
        raise RuntimeError(f"Expected {version}, got {result.stdout!r} {result.stderr!r}")
    print(result.stdout.strip(), flush=True)


def linux(root, old, new, base):
    # Only dpkg's temporary database is touched. The host supplies the libraries.
    os.environ["QT_QPA_PLATFORM"] = "offscreen"
    db = root / "var/lib/dpkg"
    for folder in ("info", "updates", "triggers"):
        (db / folder).mkdir(parents=True)
    (db / "status").touch()
    # The published baselines are the preview package, player-qt-preview, with
    # /usr/bin/player-qt. The player package replaces it with /usr/bin/player.
    previous = root / "usr/bin/player-qt"
    executable = root / "usr/bin/player"
    install = ["dpkg", f"--root={root}", "--force-depends", "--install"]
    run(*install, old)
    check(previous, base)
    # Exercise the installer's version, package and architecture guards.
    # Replace the privileged step with an explicit disposable dpkg root.
    script = (HERE / "install-deb.sh").read_text()
    if script.count("/usr/bin/pkexec /usr/bin/dpkg --install") != 1:
        raise RuntimeError("Unexpected Linux installer command")
    script = script.replace("/usr/bin/pkexec /usr/bin/dpkg --install",
                            '/usr/bin/dpkg --root="$TEST_ROOT" --force-depends --install')
    env = dict(os.environ, DPKG_ADMINDIR=str(db), TEST_ROOT=str(root))
    command = ["/bin/sh", "-c", script, "test-install", "/usr/bin", new, digest(new)]
    if not subprocess.run([*command, NEXT, base], env=env, timeout=30).returncode:
        raise RuntimeError("Installer accepted a mismatched version")
    run(*command, base, NEXT, env=env)
    check(executable, NEXT)
    if previous.exists():
        raise RuntimeError("The player package left the preview package installed")
    # Rolling back means removing player first, since it conflicts with the preview package.
    run("dpkg", f"--root={root}", "--remove", "player")
    run(*install, old)
    check(previous, base)


def mac(root, old, new, base, successor):
    stage = root / "stage"
    stage.mkdir()
    name = "Player" if successor else "Player Qt"
    live = root / (name + ".app")
    executable = live / "Contents/MacOS" / name
    run("ditto", "-x", "-k", old, root)
    original = digest(executable)
    if base != MAC_STABLE:
        check(executable, base)
    run("/bin/sh", HERE / "stage-mac.sh", live, new, digest(new), base, NEXT, "arm64", live.name, cwd=stage)
    if successor:
        def document_types(bundle):
            info = plistlib.loads((bundle / "Contents/Info.plist").read_bytes())
            types = info["CFBundleDocumentTypes"]
            for entry in types:
                entry.pop("CFBundleTypeIconFile", None)
            return types
        if document_types(live) != document_types(stage / live.name):
            raise RuntimeError("Player.app document associations changed")
    # Run the real recovery moves with a failing first launch. Never launch
    # the legacy app, which would open a window even with --headless.
    helper = (HERE / "relaunch-mac.sh").read_text()
    if helper.count('/usr/bin/open -n "$live"') != 2:
        raise RuntimeError("Unexpected macOS relaunch command")
    helper = helper.replace('/usr/bin/open -n "$live"', 'test_open "$live"')
    helper = """test_open() {
        /usr/bin/stat -f %i "$1"
        test "$(/usr/bin/stat -f %i "$1")" != "$FAIL_INODE"
    }
    """ + helper
    libc = ctypes.CDLL(None, use_errno=True)
    previous = str(live.stat().st_ino)
    candidate = str((stage / live.name).stat().st_ino)
    for fail in (True, False):
        if libc.renamex_np(os.fsencode(live), os.fsencode(stage / live.name), 2) != 0:
            raise OSError(ctypes.get_errno(), "RENAME_SWAP failed")
        check(executable, NEXT)
        # PID of an already-exited process, just like the terminated player.
        child = subprocess.Popen(["/usr/bin/true"])
        child.wait()
        result = run("/bin/sh", "-c", helper, "test-relaunch", str(child.pid), live, stage,
                     candidate, live.name, capture_output=True, text=True,
                     env=dict(os.environ, FAIL_INODE=candidate if fail else ""))
        expected = [candidate, previous] if fail else [candidate]
        if result.stdout.splitlines() != expected:
            raise RuntimeError("Unexpected macOS relaunch sequence")
        if fail:
            if digest(executable) != original:
                raise RuntimeError("Rollback did not restore the original executable")
            if base != MAC_STABLE:
                check(executable, base)
            (stage / "failed.app").rename(stage / live.name)
        elif stage.exists():
            raise RuntimeError("Successful macOS update left staging files")


def windows(root, old, new, base):
    stage = root / "stage"
    stage.mkdir()
    # The published baselines use the preview layout, PlayerQt\\player-qt.exe. The update
    # replaces the folder's contents with Player\\player.exe and keeps the folder's path.
    live = root / "PlayerQt"
    original = live / "player-qt.exe"
    executable = live / "player.exe"
    with zipfile.ZipFile(old) as package:
        package.extractall(root)
    check(original, base)
    # Successful restart removes the downloaded ZIP. Keep the release input intact.
    archive = root / "download.zip"
    shutil.copyfile(new, archive)
    env = dict(os.environ, PLAYER_LIVE=str(live), PLAYER_ARCHIVE=str(archive), PLAYER_DIGEST=digest(new),
               PLAYER_CURRENT=base, PLAYER_NEXT=NEXT, PLAYER_RESTART="0", PLAYER_PID="0")
    command = ["powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
               (HERE / "windows.ps1").read_text()]
    rejected = subprocess.run(command, cwd=stage, env=dict(env, PLAYER_DIGEST="0" * 64),
                              capture_output=True, timeout=180)
    if not rejected.returncode or b"Checksum mismatch" not in rejected.stderr or any(stage.iterdir()):
        raise RuntimeError(f"Expected checksum rejection before extraction: {rejected.stderr!r}")
    run(*command, cwd=stage, env=env)
    # Substitute just the GUI launch and run the PowerShell helper's own
    # moves, recovery and cleanup. Record which version it tried to open.
    launch = """
function Start-Process($FilePath, $WorkingDirectory) {
    # The new player.exe, or the preview's player-qt.exe after a rollback.
    if ($FilePath -ne (Join-Path $WorkingDirectory 'player.exe') -and
        $FilePath -ne (Join-Path $WorkingDirectory 'player-qt.exe')) { throw 'Wrong launch path' }
    $marker = Join-Path $WorkingDirectory 'Player.version'
    if (!(Test-Path -LiteralPath $marker)) { $marker = Join-Path $WorkingDirectory 'PlayerQt.version' }
    $version = [IO.File]::ReadAllText($marker).Trim()
    [Console]::WriteLine($version)
    if ($version -eq $env:FAIL_VERSION) { throw 'Simulated launch failure' }
}
"""
    restart = [*command[:-1], launch + command[-1]]
    env["PLAYER_RESTART"] = "1"
    previous = stage / "previous"
    failed = subprocess.run(restart, cwd=stage, env=dict(env, FAIL_VERSION=NEXT),
                            capture_output=True, text=True, timeout=60)
    if not failed.returncode or failed.stdout.splitlines() != [NEXT, base] or not archive.exists():
        raise RuntimeError(f"Failed to recover from Windows launch failure: {failed}")
    check(original, base)
    result = run(*restart, cwd=stage, env=env, capture_output=True, text=True)
    if result.stdout.splitlines() != [NEXT] or archive.exists():
        raise RuntimeError("Unexpected Windows restart or cleanup")
    check(executable, NEXT)
    check(previous / original.name, base)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("preview", type=Path)
    parser.add_argument("platform", choices=["macOS", "Linux", "Windows"])
    parser.add_argument("arch", choices=["ARM64", "X64"])
    parser.add_argument("--baseline", type=Path, help="Local copy of the published package")
    parser.add_argument("--successor", action="store_true", help="Upgrade the original macOS Player.app")
    args = parser.parse_args()
    if args.successor and (args.platform, args.arch) != ("macOS", "ARM64"):
        parser.error("--successor requires macOS ARM64")
    if args.platform == "macOS" and not args.successor:
        parser.error("macOS releases ship Player.app only; use --successor")
    arch = "arm64" if args.arch == "ARM64" else "x86_64"
    suffix = f"{args.platform}-{arch}." + ("deb" if args.platform == "Linux" else "zip")
    baselines = ({MAC_STABLE: MAC_STABLE_SHA256, RC: MAC_RC_SHA256} if args.successor
                 else {BETA: BETA_PACKAGES[suffix], RC: RC_PACKAGES[suffix]})
    if args.baseline:
        checksum = digest(args.baseline)
        baselines = {v: sha for v, sha in baselines.items() if sha == checksum}
        if not baselines:
            raise ValueError("Local baseline does not match a published package")
    # Let a stopped rehearsal clean up too.
    signal.signal(signal.SIGTERM, lambda *_: sys.exit("Interrupted"))
    for base, expected in baselines.items():
        rehearse(args, suffix, base, expected)


def rehearse(args, suffix, base, expected):
    tag = ("qt-v" if base == BETA else "v") + base
    name = ("Player-" if args.successor else "Player-Qt-") + base + "-" + suffix
    print(f"Rehearsing {name} to {NEXT}", flush=True)
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        old = args.baseline or root / name
        if not args.baseline:
            run("curl", "--fail", "--silent", "--show-error", "--location", "--proto", "=https",
                "--retry", "2", "-o", old, f"https://github.com/406labs/player/releases/download/{tag}/{name}", timeout=900)
        if digest(old) != expected:
            raise ValueError(f"Incorrect SHA-256 for {name}")
        preview = args.preview.resolve()
        if args.platform == "Linux":
            new, = preview.glob("*.deb")
            linux(root, old, new, base)
        elif args.platform == "macOS":
            archive = f"Player-{NEXT}-{suffix}" if args.successor else "Player-Qt-local.zip"
            try:
                mac(root, old, preview / archive, base, args.successor)
            finally:
                # Before the folder goes, because a deleted app stays registered.
                run("/bin/sh", HERE.parent / "macos/unregister-thumbnails.sh", root / "Player.app")
        else:
            windows(root, old, preview / "Player-local.zip", base)


if __name__ == "__main__":
    main()
