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
mkdir "$work/source/.background"
swift "$here/dmg-background.swift" "$work/source/.background/install.tiff"
cp "$work/source/Player.app/Contents/Resources/Player.icns" "$work/source/.VolumeIcon.icns"
hdiutil create -volname Player -srcfolder "$work/source" -fs HFS+ -format UDRW "$work/layout.dmg"
hdiutil attach -nobrowse -noautoopen -mountpoint "$work/mount" "$work/layout.dmg"
mounted=true
SetFile -a C "$work/mount"
# Leave extension display to Finder. SetFile -a E adds FinderInfo to the
# signed bundle, which fails codesign --strict.
python3 "$here/dmg-layout.py" "$work/mount"
hdiutil detach "$work/mount"
mounted=false
hdiutil convert "$work/layout.dmg" -format UDZO -o "$work/$name.dmg"
hdiutil verify "$work/$name.dmg"
hdiutil attach -readonly -nobrowse -noautoopen -mountpoint "$work/mount" "$work/$name.dmg"
mounted=true
app="$work/mount/Player.app"
[[ $(readlink "$work/mount/Applications") == /Applications ]]
[[ $(GetFileInfo -aC "$work/mount") == 1 ]]
cmp "$work/source/.VolumeIcon.icns" "$work/mount/.VolumeIcon.icns"
cmp "$work/source/.background/install.tiff" "$work/mount/.background/install.tiff"
python3 "$here/dmg-layout.py" --verify "$work/mount" |
    swift "$here/dmg-background.swift" "$work/mount/.background/install.tiff" --verify
[[ $(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$app/Contents/Info.plist") == com.406labs.player ]]
codesign --verify --deep --strict "$app"
cmp "$work/source/Player.app/Contents/MacOS/Player" "$app/Contents/MacOS/Player"
mtree -c -k type,link,mode,sha256digest -p "$work/source/Player.app" | mtree -p "$app"
[[ $("$app/Contents/MacOS/Player" --headless --version) == "PlayerQt $version" ]]
hdiutil detach "$work/mount"
mounted=false
mv "$work/$name.dmg" .
shasum -a 256 -b "$name.dmg" > "$name.dmg.sha256"
shasum -a 256 -c "$name.dmg.sha256"
