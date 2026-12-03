#!/bin/bash
# Build a self-contained Player.app and package it for download.
# Usage: scripts/package-release.sh <version>   (for example 0.2.0)
set -euo pipefail
cd "$(dirname "$0")/.."
version="${1:?usage: scripts/package-release.sh <version>}"
build_number="${PLAYER_BUILD_NUMBER:-1}"

rm -rf dist
./scripts/build-app.sh
app="$PWD/dist/Player.app"
plist="$app/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString $version" "$plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleVersion $build_number" "$plist"

python3 scripts/bundle-dependencies.py "$app"

# Every rewritten Mach-O needs a fresh signature, inside out.
identity="${PLAYER_SIGNING_IDENTITY:--}"
find "$app/Contents/Frameworks" "$app/Contents/Helpers" -type f -print0 |
    xargs -0 codesign --force --sign "$identity"
codesign --force --sign "$identity" "$app"
codesign --verify --deep --strict "$app"

# The bundled tools must start without Homebrew's libraries.
"$app/Contents/Helpers/ffmpeg" -hide_banner -version >/dev/null
"$app/Contents/Helpers/ffprobe" -hide_banner -version >/dev/null
"$app/Contents/Helpers/fpcalc" -version >/dev/null

name="Player-$version-macOS-$(uname -m)"
ditto -c -k --sequesterRsrc --keepParent "$app" "dist/$name.zip"
staging="$(mktemp -d)"
trap 'rm -rf "$staging"' EXIT
cp -R "$app" "$staging/"
ln -s /Applications "$staging/Applications"
hdiutil create -volname Player -srcfolder "$staging" -fs HFS+ -format UDZO -ov "dist/$name.dmg" >/dev/null
(cd dist && shasum -a 256 "$name.zip" "$name.dmg" > "$name.sha256")
printf 'Minimum macOS: %s\n' "$(/usr/libexec/PlistBuddy -c 'Print :LSMinimumSystemVersion' "$plist")"
ls -lh dist/"$name".*
