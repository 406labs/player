"""check-macos.py has to reject a bundle that only opens on the Mac that built it."""
from pathlib import Path
import os
import plistlib
import subprocess
import sys
import tempfile

checker = Path(__file__).resolve().parents[1] / "check-macos.py"
environment = {key: value for key, value in os.environ.items() if key != "MACOSX_DEPLOYMENT_TARGET"}


def build(output, target, *flags):
    output.parent.mkdir(parents=True, exist_ok=True)
    code = "int answer(void) { return 42; }" if "-dynamiclib" in flags else "int main(void) { return 0; }"
    subprocess.run(["clang", *(flag for flag in flags if isinstance(flag, Path)), "-x", "c", "-", "-o", output, f"-mmacosx-version-min={target}", *(flag for flag in flags if isinstance(flag, str))],
                   input=code, text=True, check=True, env=environment)


def check(root, name, *, library="15.0", player="15.0", install="@loader_path/../Frameworks/libanswer.dylib", rpath=None, extension=True, options=()):
    app = root / name / "Player Dev.app"
    contents = app / "Contents"
    answer = contents / "Frameworks/libanswer.dylib"
    build(answer, library, "-dynamiclib", f"-Wl,-install_name,{install}", "-Wl,-headerpad_max_install_names")
    paths = [f"-Wl,-rpath,{rpath}"] if rpath else []
    build(contents / "MacOS/Player Dev", player, answer, "-Wl,-headerpad_max_install_names", *paths)
    for helper in ("player-whisper", "player-translate", "PlayerMediaKey.app/Contents/MacOS/PlayerMediaKey"):
        build(contents / "Helpers" / helper, "15.0")
    if extension:
        build(contents / "PlugIns/PlayerThumbnails.appex/Contents/MacOS/PlayerThumbnails", "15.0")
    (contents / "Info.plist").write_bytes(plistlib.dumps({"LSMinimumSystemVersion": "15.0"}))
    result = subprocess.run([sys.executable, checker, app, *options], text=True, capture_output=True, env=environment)
    return result.returncode, result.stdout + result.stderr, contents


def expect(condition, message, output):
    if not condition:
        raise SystemExit(f"FAIL {message}\n{output}")
    print("PASS", message)


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    code, output, _ = check(root, "good")
    expect(code == 0, "a self-contained bundle for macOS 15 passes", output)
    code, output, _ = check(root, "library", library="26.0")
    expect(code and "libanswer.dylib 26.0" in output, "a library for a newer macOS fails", output)
    code, output, _ = check(root, "player", player="26.0")
    expect(code and "Player Dev 26.0" in output, "Player built for a newer macOS fails", output)
    code, output, _ = check(root, "homebrew", install="/opt/homebrew/lib/libanswer.dylib")
    expect(code and "needs external library /opt/homebrew/lib/libanswer.dylib" in output, "a Homebrew library fails", output)
    code, output, contents = check(root, "rpath", rpath="/opt/homebrew/lib")
    commands = subprocess.check_output(["otool", "-l", contents / "MacOS/Player Dev"], text=True)
    expect(code == 0 and "/opt/homebrew" not in commands, "a Homebrew search path is removed", output)
    code, output, _ = check(root, "extension", extension=False)
    expect(code and "PlayerThumbnails" in output, "a staged bundle without the Quick Look extension fails", output)
    code, output, _ = check(root, "development", extension=False, options=["--development"])
    expect(code == 0, "a development build without the extension passes", output)
    code, output, _ = check(root, "development-library", library="26.0", extension=False, options=["--development"])
    expect(code and "libanswer.dylib 26.0" in output, "a development build with a library for a newer macOS fails", output)
