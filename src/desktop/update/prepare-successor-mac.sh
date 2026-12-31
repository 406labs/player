#!/usr/bin/env bash
# Build the macOS release: Player.app from the qualified bundle, as the in-app updater expects.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
source_app=${1:?provide the qualified Player Dev.app}
out=${2:?provide a fresh output directory}
version=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$source_app/Contents/Info.plist")
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-(beta|rc)\.[1-9][0-9]*)?$ ]] || { echo "Unsupported version." >&2; exit 1; }
[[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$source_app/Contents/Info.plist")" == com.406labs.player.dev ]]
codesign --verify --deep --strict "$source_app"
mkdir "$out"
app="$out/Player.app"
ditto "$source_app" "$app"
mv "$app/Contents/MacOS/Player Dev" "$app/Contents/MacOS/Player"
/usr/bin/lipo "$app/Contents/MacOS/Player" -verify_arch arm64
python3 - "$app/Contents" "$here/macos/PlayerIdentity.plist" <<'PY'
from pathlib import Path
import plistlib
import shutil
import sys

contents = Path(sys.argv[1])
path = contents / "Info.plist"
info = plistlib.loads(path.read_bytes())
original = plistlib.loads(Path(sys.argv[2]).read_bytes())
for key in ("CFBundleName", "CFBundleIdentifier", "CFBundleExecutable", "CFBundleDocumentTypes"):
    info[key] = original[key]
# Player.app is no development build: drop the marker and the badged icon it selects.
del info["PlayerDevBuild"]
if info["CFBundleIconFile"] == "PlayerDev.icns":
    info["CFBundleIconFile"] = "Player.icns"
    (contents / "Resources/PlayerDev.icns").unlink()

path.write_bytes(plistlib.dumps(info))
extension = contents / "PlugIns/PlayerThumbnails.appex/Contents/Info.plist"
provider = plistlib.loads(extension.read_bytes())
provider["CFBundleIdentifier"] = info["CFBundleIdentifier"] + ".thumbnails"
extension.write_bytes(plistlib.dumps(provider))
helper = contents / "Helpers/PlayerMediaKey.app/Contents"
key = plistlib.loads((helper / "Info.plist").read_bytes())
key["CFBundleIdentifier"] = info["CFBundleIdentifier"] + ".media-key"
key["CFBundleName"] = info["CFBundleName"]
(helper / "Info.plist").write_bytes(plistlib.dumps(key))
shutil.copyfile(contents / "Resources" / info["CFBundleIconFile"], helper / "Resources/Icon.icns")
PY
python3 "$here/check-macos.py" "$app"
bash "$here/sign-macos.sh" "$app"
asset="Player-$version-macOS-arm64.zip"
ditto -c -k --keepParent "$app" "$out/$asset"
(cd "$out" && shasum -a 256 -b "$asset" > "$asset.sha256" && shasum -a 256 -c "$asset.sha256")
# Check the actual archive after renaming the executable and signing again.
installed="$out/extracted/Player.app"
trap 'sh "$here/macos/unregister-thumbnails.sh" "$installed"' EXIT
ditto -x -k "$out/$asset" "$out/extracted"
codesign --verify --deep --strict "$installed"
PATH=/usr/bin:/bin "$installed/Contents/Helpers/player-whisper" --version
PATH=/usr/bin:/bin "$installed/Contents/Helpers/player-translate" --version
[[ "$("$installed/Contents/MacOS/Player" --headless --version)" == "PlayerQt $version" ]]
# Nothing of the development bundle may reach a release: its name, marker or badged icon.
value() { /usr/libexec/PlistBuddy -c "Print :$1" "$installed/Contents/Info.plist"; }
[[ $(value CFBundleName) == Player && $(value CFBundleExecutable) == Player && $(value CFBundleIdentifier) == com.406labs.player ]]
# macOS tells Player's helper from Player Dev's by this name, and Control Center shows the other one.
key="$installed/Contents/Helpers/PlayerMediaKey.app/Contents"
[[ $(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$key/Info.plist") == com.406labs.player.media-key ]]
[[ $(/usr/libexec/PlistBuddy -c "Print :CFBundleName" "$key/Info.plist") == Player ]]
cmp "$installed/Contents/Resources/Player.icns" "$key/Resources/Icon.icns"
if value PlayerDevBuild >/dev/null 2>&1; then echo "Player.app is marked as a development build." >&2; exit 1; fi
# The clean icon the build generated is the only one left, and the one Finder shows.
resources="$installed/Contents/Resources"
[[ $(value CFBundleIconFile) == Player.icns && $(find "$resources" -maxdepth 1 -name '*.icns') == "$resources/Player.icns" ]]
cmp "$source_app/Contents/Resources/Player.icns" "$resources/Player.icns"
if [[ -n $(find "$installed" \( -name 'Player Dev*' -o -name 'PlayerDev*' \) -print -quit) ]]; then
    echo "Player.app contains development files." >&2
    exit 1
fi
