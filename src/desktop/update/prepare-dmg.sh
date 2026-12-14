#!/usr/bin/env bash
# Give manual installs exactly the same Player.app as the in-app updater.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tag=$(bash "$here/release-tag.sh")
[[ $tag == v* ]] || { echo "A release candidate or final version is required." >&2; exit 1; }
version=${tag#v}
name="Player-$version-macOS-arm64"
cd "${1:?provide the directory containing the verified Player ZIP}"
[[ -f "$name.zip" && ! -e "$name.dmg" ]]
[[ $(cat "$name.zip.sha256") == "$(shasum -a 256 -b "$name.zip")" ]]
work=$(mktemp -d)
mounted=false
cleanup() {
    if [[ $mounted == true ]]; then
        hdiutil detach "$work/mount" || return 1
    fi
    rm -rf "$work"
}
trap cleanup EXIT
mkdir "$work/source" "$work/mount"
ditto -x -k "$name.zip" "$work/source"
ln -s /Applications "$work/source/Applications"
hdiutil create -volname Player -srcfolder "$work/source" -fs HFS+ -format UDZO "$work/$name.dmg"
hdiutil verify "$work/$name.dmg"
hdiutil attach -readonly -nobrowse -noautoopen -mountpoint "$work/mount" "$work/$name.dmg"
mounted=true
app="$work/mount/Player.app"
[[ $(readlink "$work/mount/Applications") == /Applications ]]
[[ $(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$app/Contents/Info.plist") == com.406labs.player ]]
codesign --verify --deep --strict "$app"
cmp "$work/source/Player.app/Contents/MacOS/Player" "$app/Contents/MacOS/Player"
[[ $("$app/Contents/MacOS/Player" --headless --version) == "PlayerQt $version" ]]
hdiutil detach "$work/mount"
mounted=false
mv "$work/$name.dmg" .
shasum -a 256 -b "$name.dmg" > "$name.dmg.sha256"
shasum -a 256 -c "$name.dmg.sha256"
