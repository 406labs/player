"""Resolve leftover framework references in the staged, unsigned Qt test bundle."""
from pathlib import Path
import os
import subprocess
import sys


def run(*args):
    return subprocess.check_output(args, text=True)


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


if __name__ == "__main__":
    check(Path(sys.argv[1]))
