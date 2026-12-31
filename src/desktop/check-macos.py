"""Resolve leftover references in a Mac bundle, then fail unless it is self-contained and opens on its minimum macOS."""
from pathlib import Path
import os
import plistlib
import re
import subprocess
import sys


def run(*args):
    return subprocess.check_output(args, text=True)


def version(value):
    parts = tuple(map(int, value.split(".")))
    return parts + (0,) * (3 - len(parts))


def load_commands(binaries):
    """Every line of the binaries' load commands, as (binary, command, words)."""
    command = None
    for line in run("otool", "-l", *binaries).splitlines():
        name = re.sub(r"( \(architecture \w+\))?:$", "", line)
        words = line.split()
        if name in binaries:
            binary = name
        elif words[:1] == ["cmd"]:
            command = words[1]
        else:
            yield binary, command, words


def search_paths(binaries):
    found = {}
    for binary, command, words in load_commands(binaries):
        if command == "LC_RPATH" and words[:1] == ["path"]:
            path = " ".join(words[1:-2])
            if path.startswith("/") and not path.startswith(("/usr/lib/", "/System/Library/")):
                found.setdefault(binary, []).append(path)
    return found


def check(app, development=False):
    contents = (app / "Contents").resolve()
    frameworks = contents / "Frameworks"
    archs = run("lipo", "-archs", next((contents / "MacOS").glob("Player*"))).split()
    helpers = [contents / "Helpers" / name for name in ("player-whisper", "player-translate", "PlayerMediaKey.app/Contents/MacOS/PlayerMediaKey")]
    extension = contents / "PlugIns/PlayerThumbnails.appex/Contents/MacOS/PlayerThumbnails"
    # Development builds go without the extension, so that running them doesn't register it.
    for program in helpers if development else (*helpers, extension):
        if not program.is_file() or not os.access(program, os.X_OK):
            raise SystemExit(f"Missing helper or Quick Look extension: {program}")
        run("lipo", program, "-verify_arch", *archs)
    # Batch otool calls so inspecting all plugins is inexpensive.
    binaries = [str(p) for p in contents.rglob("*")
                if not p.is_symlink() and p.is_file()
                and (p.suffix == ".dylib" or os.access(p, os.X_OK))]
    for line in run("otool", "-L", *binaries).splitlines():
        if not line.startswith("\t"):
            binary = Path(line.rstrip(":"))
            continue
        dep = line.strip().split(" (compatibility version")[0]
        if dep.startswith(("/usr/lib/", "/System/Library/")):
            continue
        if dep.startswith("@rpath/"):
            target = (frameworks / dep.removeprefix("@rpath/")).resolve()
        elif dep.startswith("@loader_path/"):
            target = (binary.parent / dep.removeprefix("@loader_path/")).resolve()
        elif dep.startswith("@executable_path/"):
            target = (contents / "MacOS" / dep.removeprefix("@executable_path/")).resolve()
        else:
            raise SystemExit(f"{binary} needs external library {dep}")
        if not target.is_relative_to(contents) or not target.is_file():
            raise SystemExit(f"{binary} cannot load {dep} from the bundle")
        if dep.startswith("@rpath/") and target != binary:
            local = "@loader_path/" + os.path.relpath(target, binary.parent)
            run("install_name_tool", "-change", dep, local, binary)

    # Homebrew and Xcode leave absolute search paths behind. Nothing here needs them.
    for binary, paths in search_paths(binaries).items():
        for path in paths:
            run("install_name_tool", "-delete_rpath", path, binary)

    # MacInfo.plist.in records the deployment target Player was built for. The bundle
    # declares that minimum and no other, so every binary inside has to run there.
    path = contents / "Info.plist"
    info = plistlib.loads(path.read_bytes())
    target = os.environ.get("MACOSX_DEPLOYMENT_TARGET") or info.get("LSMinimumSystemVersion")
    if not target:
        raise SystemExit("Bundle declares no minimum macOS. Rebuild it or set MACOSX_DEPLOYMENT_TARGET")
    needs = {}
    for binary, command, words in load_commands(binaries):
        if len(words) == 2 and (words[0] == "minos" or (words[0], command) == ("version", "LC_VERSION_MIN_MACOSX")):
            needs[binary] = max(needs.get(binary, "0"), words[1], key=version)
    if not needs:
        raise SystemExit("Cannot determine the minimum macOS version")
    needs["Info.plist"] = info.get("LSMinimumSystemVersion", "0")
    newer = sorted((b for b in needs if version(needs[b]) > version(target)), key=lambda b: version(needs[b]), reverse=True)
    if newer:
        listed = ", ".join(f"{Path(b).name} {needs[b]}" for b in newer[:5]) + (f" and {len(newer) - 5} more" if len(newer) > 5 else "")
        raise SystemExit(f"Bundle requires macOS {needs[newer[0]]}, above Player's minimum of {target}: {listed}")
    if info.get("LSMinimumSystemVersion") != target:
        info["LSMinimumSystemVersion"] = target
        path.write_bytes(plistlib.dumps(info))
    print("Minimum macOS", target)


if __name__ == "__main__":
    check(Path(sys.argv[1]), development="--development" in sys.argv[2:])
