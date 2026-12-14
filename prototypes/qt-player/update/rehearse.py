"""Rehearse a side-by-side preview upgrade in a disposable directory."""

import argparse
import ctypes
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile


HERE = Path(__file__).resolve().parent
BASE = "0.1.0-beta.3"
NEXT = (HERE.parent / "VERSION.txt").read_text().strip()
# Pin the first release available for every architecture. Never run a
# downloaded binary based solely on a manifest from that same download.
PACKAGES = {
    "Linux-arm64.deb": "196bbbbef85ff191519dce5365eef22cdcbc3d04aaccfe9a654eda6172f38f0e",
    "Linux-x86_64.deb": "3b70d75f5859b5f0f58ea2a1021705b1d8111f33026eb331b7ecffb885c5c248",
    "macOS-arm64.zip": "35581a9802caa8681bace74a70c0ce6a1dd1d363969680b16830644afd49127b",
    "Windows-arm64.zip": "e7b5c28993df6efd460615a2a49d3c0b22d3f10335059d35e10588ee0c3535bb",
    "Windows-x86_64.zip": "a82a7d8f22a35d73ee90fb2899f041f6bf6c370d9ed11b4d3ea53fefa03acff9",
}


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(block)
    return sha.hexdigest()


def run(*args, **kwargs):
    return subprocess.run(args, check=True, timeout=180, **kwargs)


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


def mac(root, old, new):
    stage = root / "stage"
    stage.mkdir()
    live = root / "Player Qt.app"
    executable = live / "Contents/MacOS/Player Qt"
    run("ditto", "-x", "-k", old, root)
    check(executable, BASE)
    run("/bin/sh", HERE / "stage-mac.sh", live, new, digest(new), BASE, NEXT, "arm64", cwd=stage)
    # Exercise the same atomic swap without calling open or touching /Applications.
    libc = ctypes.CDLL(None, use_errno=True)
    for version in (NEXT, BASE):
        if libc.renamex_np(os.fsencode(live), os.fsencode(stage / live.name), 2) != 0:
            raise OSError(ctypes.get_errno(), "RENAME_SWAP failed")
        check(executable, version)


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
    parser.add_argument("--baseline", type=Path, help="Local copy of the public beta.3 package")
    args = parser.parse_args()
    arch = "arm64" if args.arch == "ARM64" else "x86_64"
    suffix = f"{args.platform}-{arch}." + ("deb" if args.platform == "Linux" else "zip")
    expected = PACKAGES[suffix]
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        name = f"Player-Qt-{BASE}-{suffix}"
        old = args.baseline or root / name
        if not args.baseline:
            run("curl", "--fail", "--silent", "--show-error", "--location", "--proto", "=https",
                "--retry", "2", "-o", old, f"https://github.com/406labs/player/releases/download/qt-v{BASE}/{name}")
        if digest(old) != expected:
            raise ValueError(f"Incorrect SHA-256 for {name}")
        preview = args.preview.resolve()
        if args.platform == "Linux":
            new, = preview.glob("*.deb")
            linux(root, old, new)
        elif args.platform == "macOS":
            mac(root, old, preview / "Player-Qt-local.zip")
        else:
            windows(root, old, preview / "PlayerQt-local.zip")


if __name__ == "__main__":
    main()
