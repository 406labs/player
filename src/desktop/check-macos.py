"""Resolve leftover framework references in the staged, unsigned Qt test bundle."""
from pathlib import Path
import os
import platform
import plistlib
import re
import subprocess
import sys


def run(*args):
    return subprocess.check_output(args, text=True)


def version(value):
    parts = tuple(map(int, value.split(".")))
    return parts + (0,) * (3 - len(parts))


def check(app):
    contents = (app / "Contents").resolve()
    frameworks = contents / "Frameworks"
    archs = run("lipo", "-archs", next((contents / "MacOS").glob("Player*"))).split()
    helpers = [contents / "Helpers" / name for name in ("player-whisper", "player-translate")]
    extension = contents / "PlugIns/PlayerThumbnails.appex/Contents/MacOS/PlayerThumbnails"
    for program in (*helpers, extension):
        if not program.is_file() or not os.access(program, os.X_OK):
            raise SystemExit(f"Missing subtitle helper or Quick Look extension: {program}")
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

    # MacInfo.plist.in records the deployment target Player was built for. The bundle
    # declares that minimum and no other, so every binary inside has to run there.
    path = contents / "Info.plist"
    info = plistlib.loads(path.read_bytes())
    release = os.environ.get("MACOSX_DEPLOYMENT_TARGET")
    target = release or info.get("LSMinimumSystemVersion")
    if not target:
        raise SystemExit("Bundle declares no minimum macOS. Rebuild it or set MACOSX_DEPLOYMENT_TARGET")
    needs = {}
    command = None
    for line in run("otool", "-l", *binaries).splitlines():
        name = re.sub(r"( \(architecture \w+\))?:$", "", line)
        words = line.split()
        if name in binaries:
            binary = name
        elif words[:1] == ["cmd"]:
            command = words[1]
        elif len(words) == 2 and (words[0] == "minos" or (words[0], command) == ("version", "LC_VERSION_MIN_MACOSX")):
            needs[binary] = max(needs.get(binary, "0"), words[1], key=version)
    if not needs:
        raise SystemExit("Cannot determine the minimum macOS version")
    needs["Info.plist"] = info.get("LSMinimumSystemVersion", "0")
    newer = sorted((b for b in needs if version(needs[b]) > version(target)), key=lambda b: version(needs[b]), reverse=True)

    def listed(found):
        return ", ".join(f"{Path(b).name} {needs[b]}" for b in found[:5]) + (f" and {len(found) - 5} more" if len(found) > 5 else "")
    if release and newer:
        raise SystemExit(f"Bundle requires macOS {needs[newer[0]]}, above the deployment target of {target}: {listed(newer)}")
    # Check Player, the thumbnail extension and our helpers even on local builds.
    own = [b for b in newer if Path(b).parent.name == "MacOS" or Path(b) in helpers]
    if own:
        raise SystemExit(f"Player was built for a newer macOS than its minimum of {target}: {listed(own)}")
    if newer:
        # Homebrew builds libraries for the Mac they are installed on. Only a release check
        # proves the declared minimum, so this bundle must still open here.
        print(f"warning: {len(newer)} bundled libraries were built for a newer macOS than Player's minimum of {target}: "
              f"{listed(newer)}.\nThis local build is only verified on this Mac, macOS {platform.mac_ver()[0]}. "
              "A release check sets MACOSX_DEPLOYMENT_TARGET and fails instead.", file=sys.stderr)
    info["LSMinimumSystemVersion"] = target
    path.write_bytes(plistlib.dumps(info))
    print("Minimum macOS", info["LSMinimumSystemVersion"])


if __name__ == "__main__":
    check(Path(sys.argv[1]))
