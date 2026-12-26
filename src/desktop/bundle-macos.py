"""Make the linked Player Dev.app self-contained and able to open on its minimum macOS.

CMake runs this at the end of every bundle build. Homebrew builds its libraries for the Mac
they are installed on. When that is no newer than Player's minimum, as on the macOS 15
release runners, macdeployqt bundles them. On a newer Mac the libraries come from an
installed release of Player, which carries the same ones built for macOS 15.
"""
from pathlib import Path
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys

here = Path(__file__).resolve().parent
# What a release and Player Dev have in common. Everything else is built from this source.
SHARED = ("Frameworks", "Resources/qml", "Helpers/ffmpeg", "Helpers/ffprobe")
ADVICE = ("Install the latest release of Player, or point the CMake option PLAYER_QT_MAC_LIBRARIES "
          "at a Player.app with matching libraries.")


def run(*args, **options):
    return subprocess.check_output(args, text=True, **options)


def version(value):
    parts = tuple(map(int, value.split(".")))
    return parts + (0,) * (3 - len(parts))


def dependencies(binary):
    """Libraries a binary loads, with the version each had when the binary was linked."""
    return re.findall(r"^\t(.+) \(compatibility version \S+, current version ([\d.]+)", run("otool", "-L", binary), re.M)


def external(binary):
    return [(dep, linked) for dep, linked in dependencies(binary)
            if not dep.startswith(("/usr/lib/", "/System/Library/", "@"))]


def minimum(binary):
    return max(re.findall(r"^\s+minos ([\d.]+)$", run("otool", "-l", binary), re.M), key=version, default="0")


def clear(contents):
    for name in SHARED:
        path = contents / name
        shutil.rmtree(path) if path.is_dir() else path.unlink(missing_ok=True)
    shutil.rmtree(contents / "PlugIns", ignore_errors=True)


def deploy(app, own, brew):
    """Bundle Homebrew's libraries, which already run on Player's minimum."""
    helpers = app / "Contents/Helpers"
    for tool in ("ffmpeg", "ffprobe"):
        shutil.copy(brew / "bin" / tool, helpers / tool)
        (helpers / tool).chmod(0o755)
    # macdeployqt looks for QtSvg through the executable's own search paths.
    run("install_name_tool", "-add_rpath", brew / "opt/qtsvg/lib", own[0])
    subprocess.run([brew / "bin/macdeployqt", app, f"-qmldir={here}", "-no-strip", "-no-codesign", f"-libpath={brew / 'lib'}",
                    *(f"-executable={helpers / name}" for name in ("player-whisper", "player-translate", "ffmpeg", "ffprobe"))], check=True)


def borrow(app, release):
    """Bundle the libraries of an installed release instead of Homebrew's."""
    contents, source = app / "Contents", release / "Contents"
    plugins = (f"PlugIns/{path.name}" for path in (source / "PlugIns").iterdir() if path.suffix != ".appex")
    (contents / "PlugIns").mkdir()
    # Clones take no space on APFS.
    for name in (*SHARED, *plugins):
        run("cp", "-cR", source / name, contents / name)


def relink(app, own):
    """Load the bundled libraries wherever the linker left a path to Homebrew's."""
    frameworks = app / "Contents/Frameworks"
    older = set()
    for binary in own:
        # The Quick Look extension is beside the app until stage-macos.sh puts it in PlugIns.
        inside = binary.is_relative_to(app)
        folder = binary.parent if inside else app / "Contents/PlugIns" / binary.parent.relative_to(app.parent)
        changes = []
        for dep, linked in external(binary):
            library = frameworks / re.search(r"[^/]+\.framework/.+$|[^/]+$", dep).group()
            if not library.is_file():
                raise SystemExit(f"{binary.name} needs {library.name}, which the bundled libraries don't include. {ADVICE}")
            bundled = dependencies(library)[0][1]
            if version(bundled) < version(linked):
                older.add(f"{library.name} {bundled}, built against {linked}")
            changes += ["-change", dep, "@loader_path/" + os.path.relpath(library, folder)]
        if changes:
            run("install_name_tool", *changes, binary)
    if older:
        print(f"warning: the bundled libraries are older than Homebrew's: {'; '.join(sorted(older))}. {ADVICE}", file=sys.stderr)


def add_libraries(app, own, linked, target, release):
    contents = app / "Contents"
    brew = Path(run("brew", "--prefix").strip())
    modules = json.loads(run(brew / "opt/qtdeclarative/share/qt/libexec/qmlimportscanner",
                             "-rootPath", here, "-importPath", brew / "share/qt/qml"))
    modules = sorted({item["relativePath"] for item in modules if item.get("relativePath")})
    borrowed = any(version(minimum(dep)) > version(target) for dep in [*linked, brew / "bin/ffmpeg"])
    if borrowed:
        if not (release / "Contents/Frameworks").is_dir():
            raise SystemExit("Homebrew's libraries need a newer macOS than Player's minimum, so this build uses the ones "
                             f"in a release of Player, and there is none at {release}. {ADVICE}")
        # The release's signature names every file in it.
        source = f"{release}\n" + (release / "Contents/_CodeSignature/CodeResources").read_text()
    else:
        # Homebrew keeps each version of a library in a folder of its own.
        source = "\n".join([*sorted(os.path.realpath(dep) for dep in linked), *modules])

    # Bundling them again after every link would slow down development.
    stamp = app.parent / "player-libraries.stamp"
    if not (contents / "Frameworks").is_dir() or not stamp.is_file() or stamp.read_text() != source:
        stamp.unlink(missing_ok=True)
        clear(contents)
        if borrowed:
            borrow(app, release)
        else:
            deploy(app, own, brew)
        stamp.write_text(source)
    relink(app, own)
    # A new import in the interface has to exist in the release too.
    missing = [module for module in modules if not (contents / "Resources/qml" / module).is_dir()]
    if missing:
        raise SystemExit(f"The bundled libraries have no QML module {', '.join(missing)}. {ADVICE}")


def signed(app):
    return subprocess.run(["codesign", "--verify", "--deep", "--strict", app], capture_output=True).returncode == 0


def bundle(app, release):
    contents = app / "Contents"
    info = plistlib.loads((contents / "Info.plist").read_bytes())
    own = [contents / "MacOS" / info["CFBundleExecutable"],
           contents / "Helpers/player-whisper", contents / "Helpers/player-translate",
           app.parent / "PlayerThumbnails.appex/Contents/MacOS/PlayerThumbnails"]
    # Finder keeps the themed icon Player Dev gives itself in the bundle, where codesign rejects it.
    (app / "Icon\r").unlink(missing_ok=True)
    subprocess.run(["xattr", "-d", "com.apple.FinderInfo", app], capture_output=True)

    # Only a relinked binary loads libraries from outside the bundle again.
    linked = {dep for binary in own for dep, _ in external(binary)}
    if linked:
        add_libraries(app, own, linked, info["LSMinimumSystemVersion"], release)
    subprocess.run([sys.executable, here / "check-macos.py", app, "--development"], check=True)
    if not signed(app):
        # A local build is never signed for distribution. stage-macos.sh does that.
        signing = subprocess.run(["bash", here / "sign-macos.sh", app], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                 env={**os.environ, "PLAYER_QT_MAC_SIGN_IDENTITY": "-"})
        if signing.returncode:
            raise SystemExit(f"Cannot sign {app}\n{signing.stdout}")
    # macOS binds every symbol at launch, so this also proves that the libraries fit.
    for command in ([own[0], "--headless", "--version"], [own[1], "--version"], [own[2], "--version"],
                    [contents / "Helpers/ffmpeg", "-version"], [contents / "Helpers/ffprobe", "-version"]):
        subprocess.run(command, check=True, stdout=subprocess.DEVNULL, env={**os.environ, "PATH": "/usr/bin:/bin"})


if __name__ == "__main__":
    bundle(Path(sys.argv[1]).resolve(), Path(sys.argv[2]))
