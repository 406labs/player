#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
python3 scripts/build-mpv.py
mpv_prefix="$PWD/.build/vendor/mpv/install"
export PKG_CONFIG_PATH="$mpv_prefix/lib/pkgconfig:$(brew --prefix)/lib/pkgconfig:$(brew --prefix)/opt/libarchive/lib/pkgconfig:$(brew --prefix)/opt/luajit/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
swift build -c release
bin_dir="$(swift build -c release --show-bin-path)"
app="$PWD/dist/Player.app"
# A previously launched build can carry Finder custom-icon metadata that codesign rejects.
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" "$app/Contents/Frameworks"
cp "$bin_dir/Player" "$app/Contents/MacOS/Player"
cp "$mpv_prefix/lib/libmpv.2.dylib" "$app/Contents/Frameworks/libmpv.2.dylib"
cp "$mpv_prefix/player-mpv-build.json" "$app/Contents/Resources/"
mkdir -p "$app/Contents/Resources/Licenses/mpv"
cp "$mpv_prefix/share/player-mpv/"* "$app/Contents/Resources/Licenses/mpv/"
# Resolve libmpv from this app even if Homebrew is upgraded or the app is moved.
python3 - "$app/Contents/MacOS/Player" <<'PY'
import subprocess, sys
binary = sys.argv[1]
loads = subprocess.check_output(['otool', '-L', binary], text=True).splitlines()[1:]
mpv = [line.strip().split(' (compatibility', 1)[0] for line in loads
       if line.strip().split(' (compatibility', 1)[0].endswith('/libmpv.2.dylib')]
if len(mpv) != 1:
    raise SystemExit(f'Expected exactly one libmpv dependency, found: {mpv}')
subprocess.run(['install_name_tool', '-change', mpv[0],
                '@executable_path/../Frameworks/libmpv.2.dylib', binary], check=True)
PY
install_name_tool -id '@rpath/libmpv.2.dylib' "$app/Contents/Frameworks/libmpv.2.dylib"
cp Support/Info.plist "$app/Contents/Info.plist"
# Source builds report their nearest release and commit count. Packaged releases
# override both values with the release tag and CI build number before signing.
if tag="$(git describe --tags --abbrev=0 --match 'v[0-9]*' 2>/dev/null)"; then
    /usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString ${tag#v}" "$app/Contents/Info.plist"
    /usr/libexec/PlistBuddy -c "Set :CFBundleVersion $(git rev-list --count HEAD)" "$app/Contents/Info.plist"
fi
mkdir -p "$app/Contents/Resources/Licenses/Player"
cp LICENSE "$app/Contents/Resources/Licenses/Player/LICENSE"
cp -R "$bin_dir/Player_Player.bundle" "$app/Contents/Resources/"
cp Sources/Player/Resources/FinderProgress.applescript "$app/Contents/Resources/"
cat Sources/Player/AppIcon.swift Support/CreateIcon.swift > .build/CreateIcon.swift
swift .build/CreateIcon.swift .build/Player.iconset
iconutil -c icns .build/Player.iconset -o "$app/Contents/Resources/Player.icns"
cat Sources/Player/AppIcon.swift Support/CreateDocumentIcon.swift > .build/CreateDocumentIcon.swift
swift .build/CreateDocumentIcon.swift .build/PlayerDocument.iconset
iconutil -c icns .build/PlayerDocument.iconset -o "$app/Contents/Resources/PlayerDocument.icns"
# Reuse a stable designated requirement across builds. Self-signed identities
# still have per-build Keychain partitions; use an Apple-issued identity to avoid that.
# A developer/distribution identity can also be supplied explicitly.
signing_identity="${PLAYER_SIGNING_IDENTITY:-}"
if [ -z "$signing_identity" ]; then
    signing_identity="$(security find-identity -v -p codesigning | awk '/"Player Local Development"/ { print $2; exit }')"
fi
if [ -z "$signing_identity" ]; then
    signing_identity="-"
    printf 'No persistent signing identity found; ad-hoc builds may prompt for Keychain access after updates.\n' >&2
fi
codesign --force --sign "$signing_identity" "$app/Contents/Frameworks/libmpv.2.dylib"
python3 - "$app" <<'PY'
import hashlib, json, sys
from pathlib import Path
app = Path(sys.argv[1])
manifest = app / 'Contents/Resources/player-mpv-build.json'
data = json.loads(manifest.read_text())
data['bundled_library_sha256'] = hashlib.sha256(
    (app / 'Contents/Frameworks/libmpv.2.dylib').read_bytes()).hexdigest()
manifest.write_text(json.dumps(data, indent=2) + '\n')
PY
codesign --force --sign "$signing_identity" "$app"
codesign --verify --deep --strict "$app"
printf 'Built %s\n' "$app"
