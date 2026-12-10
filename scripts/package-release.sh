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

./scripts/bundle-app.sh "$app"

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
