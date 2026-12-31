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
volume=
disk=
image=
attach_image() {
    # Create the native background bookmark at Finder's normal mount location.
    # Ask hdiutil for the actual path in case another Player disk is mounted,
    # and for the whole disk the volume lives on, so it can be ejected even
    # after a failed attempt has already unmounted the volume.
    # Remember the image by its resolved path, so a detach never reaches
    # another image that later receives the same disk number.
    image=$(python3 -c 'import os, sys; print(os.path.realpath(sys.argv[1]))' "${@: -1}")
    local attached
    attached=$(hdiutil attach -nobrowse -noautoopen -plist "$@" | python3 -c '
import plistlib, re, sys
entities = plistlib.loads(sys.stdin.buffer.read())["system-entities"]
mounted = next(e for e in entities if "mount-point" in e)
print(re.sub(r"s[0-9]+$", "", mounted["dev-entry"]))
print(mounted["mount-point"])
')
    disk=${attached%%$'\n'*}
    volume=${attached#*$'\n'}
    [[ $(image_disk) == "$disk" ]] || {
        echo "$disk is not the disk hdiutil lists for $image." >&2
        return 1
    }
}
image_disk() {
    # Print the whole disk the image is attached to now, or nothing once it
    # has been ejected. hdiutil info keeps the mapping after an unmount, but
    # lists the path as given, such as /var for mktemp's /private/var.
    hdiutil info -plist | python3 -c '
import os, plistlib, sys
for i in plistlib.loads(sys.stdin.buffer.read()).get("images", []):
    if os.path.realpath(i.get("image-path", "")) == sys.argv[1]:
        print(min((e["dev-entry"] for e in i.get("system-entities", [])), key=len))
' "$image"
}
detach_image() {
    sh "$here/../macos/unregister-thumbnails.sh" "$volume/Player.app"
    # macOS sometimes keeps the disk busy for a moment after it was written to
    # or checked. Try again after a short pause; a disk that stays busy fails.
    # Another process may eject the image between attempts, and macOS can
    # then give its disk number to a different image, so look up the image's
    # disk before each attempt instead of reusing the first one.
    local attempt current
    for attempt in 1 2 3 4 5; do
        if current=$(image_disk) && { [[ -z $current ]] || hdiutil detach "$current"; }; then
            volume= disk= image=
            return 0
        fi
        (( attempt < 5 )) && sleep 3
    done
    return 1
}
cleanup() {
    if [[ -n $volume ]]; then
        detach_image || return 1
    fi
    rm -rf "$work"
}
trap cleanup EXIT
mkdir "$work/source"
ditto -x -k "$name.zip" "$work/source"
ln -s /Applications "$work/source/Applications"
mkdir "$work/source/.background"
swift "$here/dmg-background.swift" "$work/source/.background/install.tiff"
cp "$work/source/Player.app/Contents/Resources/Player.icns" "$work/source/.VolumeIcon.icns"
hdiutil create -volname Player -srcfolder "$work/source" -fs HFS+ -format UDRW "$work/layout.dmg"
attach_image "$work/layout.dmg"
SetFile -a C "$volume"
# Leave extension display to Finder. SetFile -a E adds FinderInfo to the
# signed bundle, which fails codesign --strict.
swift "$here/dmg-background.swift" "$volume/.background/install.tiff" --bookmark |
    python3 "$here/dmg-layout.py" "$volume"
detach_image
hdiutil convert "$work/layout.dmg" -format UDZO -o "$work/$name.dmg"
hdiutil verify "$work/$name.dmg"
attach_image -readonly "$work/$name.dmg"
app="$volume/Player.app"
[[ $(readlink "$volume/Applications") == /Applications ]]
[[ $(GetFileInfo -aC "$volume") == 1 ]]
cmp "$work/source/.VolumeIcon.icns" "$volume/.VolumeIcon.icns"
cmp "$work/source/.background/install.tiff" "$volume/.background/install.tiff"
python3 "$here/dmg-layout.py" --verify "$volume" |
    swift "$here/dmg-background.swift" "$volume/.background/install.tiff" --verify
[[ $(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$app/Contents/Info.plist") == com.406labs.player ]]
codesign --verify --deep --strict "$app"
PATH=/usr/bin:/bin "$app/Contents/Helpers/player-whisper" --version | grep -F "(CPU: "
PATH=/usr/bin:/bin "$app/Contents/Helpers/player-translate" --version | grep -F "(CPU: "
cmp "$work/source/Player.app/Contents/MacOS/Player" "$app/Contents/MacOS/Player"
mtree -c -k type,link,mode,sha256digest -p "$work/source/Player.app" | mtree -p "$app"
[[ $("$app/Contents/MacOS/Player" --headless --version) == "PlayerQt $version" ]]
detach_image
mv "$work/$name.dmg" .
shasum -a 256 -b "$name.dmg" > "$name.dmg.sha256"
shasum -a 256 -c "$name.dmg.sha256"
