"""Rehearse an upgrade and rollback in a disposable directory."""

import argparse
import ctypes
import hashlib
import os
from pathlib import Path
import plistlib
import subprocess
import tempfile
import zipfile


HERE = Path(__file__).resolve().parent
BASE = "0.1.0-beta.4"
MAC_STABLE = "0.4.0"
MAC_STABLE_SHA256 = "41398755831a85db5de3800e1fff2f4a3285eda1726a77792b10da14cd6bd63c"
NEXT = (HERE.parent / "VERSION.txt").read_text().strip()
# Pin the last published beta before the 1.0 transition. Never run a
# downloaded binary based solely on a manifest from that same download.
PACKAGES = {
    "Linux-arm64.deb": "96d8dd76d47cbf50f0191e2f85bb7089ff8fa8d06e4bcdfcd590eac9a1780289",
    "Linux-x86_64.deb": "87ed4a700c5012e1d898bcbaee989c5eb45bd69b2a731e7e7b197e0c7780b6ee",
    "macOS-arm64.zip": "58e63c3e16db873e71bb21d68d398722f2621dfdb3e314d2c2d5c67f79ceae9a",
    "Windows-arm64.zip": "46bf2e3980b6709085d7ded94b5c338cae5cedde058435a4ae4f391591d7bc65",
    "Windows-x86_64.zip": "5c495db7c9fa0a8955371c0c7d9423cf9f0891fbf86f6db7f62b5e2146661253"
}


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


def linux(root, old, new):
    # Only dpkg's temporary database is touched. The host supplies the libraries.
    os.environ["QT_QPA_PLATFORM"] = "offscreen"
    db = root / "var/lib/dpkg"
    for folder in ("info", "updates", "triggers"):
        (db / folder).mkdir(parents=True)
    (db / "status").touch()
    for package, version in ((old, BASE), (new, NEXT), (old, BASE)):
        run("dpkg", f"--root={root}", "--force-depends", "--install", package)
        check(root / "usr/bin/player-qt", version)


def mac(root, old, new, successor):
    stage = root / "stage"
    stage.mkdir()
    name = "Player" if successor else "Player Qt"
    base = MAC_STABLE if successor else BASE
    live = root / (name + ".app")
    executable = live / "Contents/MacOS" / name
    run("ditto", "-x", "-k", old, root)
    original = digest(executable)
    if not successor:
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
    # Exercise the same atomic swap without calling open or touching /Applications.
    libc = ctypes.CDLL(None, use_errno=True)
    for version in (NEXT, base):
        if libc.renamex_np(os.fsencode(live), os.fsencode(stage / live.name), 2) != 0:
            raise OSError(ctypes.get_errno(), "RENAME_SWAP failed")
        # The original Mac app would open a window if invoked with --version.
        if version == NEXT or not successor:
            check(executable, version)
    if digest(executable) != original:
        raise RuntimeError("Rollback did not restore the original executable")


def windows(root, old, new):
    stage = root / "stage"
    stage.mkdir()
    live = root / "PlayerQt"
    executable = live / "player-qt.exe"
    with zipfile.ZipFile(old) as package:
        package.extractall(root)
    check(executable, BASE)
    env = dict(os.environ, PLAYER_LIVE=str(live), PLAYER_ARCHIVE=str(new), PLAYER_DIGEST=digest(new),
               PLAYER_CURRENT=BASE, PLAYER_NEXT=NEXT, PLAYER_RESTART="0", PLAYER_PID="0")
    command = ["powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
               (HERE / "windows.ps1").read_text()]
    rejected = subprocess.run(command, cwd=stage, env=dict(env, PLAYER_DIGEST="0" * 64),
                              capture_output=True, timeout=180)
    if not rejected.returncode or b"Checksum mismatch" not in rejected.stderr or any(stage.iterdir()):
        raise RuntimeError(f"Expected checksum rejection before extraction: {rejected.stderr!r}")
    run(*command, cwd=stage, env=env)
    # Keep the desktop closed. Simulate the moves around a failed launch.
    previous = stage / "previous"
    live.rename(previous)
    (stage / live.name).rename(live)
    check(executable, NEXT)
    live.rename(stage / live.name)
    previous.rename(live)
    check(executable, BASE)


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
    arch = "arm64" if args.arch == "ARM64" else "x86_64"
    suffix = f"{args.platform}-{arch}." + ("deb" if args.platform == "Linux" else "zip")
    if args.successor:
        expected = MAC_STABLE_SHA256
        tag, name = f"v{MAC_STABLE}", f"Player-{MAC_STABLE}-{suffix}"
    else:
        expected = PACKAGES[suffix]
        tag, name = f"qt-v{BASE}", f"Player-Qt-{BASE}-{suffix}"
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
            linux(root, old, new)
        elif args.platform == "macOS":
            archive = f"Player-{NEXT}-{suffix}" if args.successor else "Player-Qt-local.zip"
            mac(root, old, preview / archive, args.successor)
        else:
            windows(root, old, preview / "PlayerQt-local.zip")


if __name__ == "__main__":
    main()
