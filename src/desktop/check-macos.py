"""Resolve leftover framework references in the staged, unsigned Qt test bundle."""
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


def check(app):
    contents = (app / "Contents").resolve()
    frameworks = contents / "Frameworks"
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

    # A bundled codec can raise the minimum OS above the main executable's.
    # Record the same requirement for Finder and the Swift upgrade path.
    commands = run("otool", "-l", *binaries)
    versions = re.findall(r"^\s*minos\s+([0-9.]+)", commands, re.MULTILINE)
    versions += re.findall(r"cmd LC_VERSION_MIN_MACOSX\s+cmdsize \d+\s+version ([0-9.]+)", commands)
    if not versions:
        raise SystemExit("Cannot determine the minimum macOS version")
    path = contents / "Info.plist"
    info = plistlib.loads(path.read_bytes())
    versions.append(info.get("LSMinimumSystemVersion", "0"))
    minimum = max(versions, key=version)
    target = os.environ.get("MACOSX_DEPLOYMENT_TARGET")
    if target and version(minimum) > version(target):
        raise SystemExit(f"Bundle requires macOS {minimum}, above the deployment target of {target}")
    info["LSMinimumSystemVersion"] = minimum
    path.write_bytes(plistlib.dumps(info))
    print("Minimum macOS", info["LSMinimumSystemVersion"])


if __name__ == "__main__":
    check(Path(sys.argv[1]))
