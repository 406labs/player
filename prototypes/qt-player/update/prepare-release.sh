#!/usr/bin/env bash
# Recheck the qualified package before giving it the public updater filename.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
version=$(tr -d '\r' < "$here/VERSION.txt")
[[ $version =~ ^(0|[1-9][0-9]{0,7})\.(0|[1-9][0-9]{0,7})\.(0|[1-9][0-9]{0,7})(-beta\.[1-9][0-9]{0,7})?$ ]] || exit 1
preview=${1:?provide a qualified preview directory}
platform=${2:?provide the runner OS}
case "${3:?provide the runner architecture}" in
    ARM64|arm64) arch=arm64; debarch=arm64 ;;
    X64|x86_64) arch=x86_64; debarch=amd64 ;;
    *) echo "Unknown architecture" >&2; exit 1 ;;
esac
out=${4:?provide a fresh release directory}
manifest=SHA256SUMS
checksum=(sha256sum)
case "$platform" in
    macOS) name=Player-Qt-local.zip; checksum=(shasum -a 256) ;;
    Windows) name=PlayerQt-local.zip ;;
    Linux)
        name="player-qt-preview_${version/-beta./~beta.}_$debarch.deb"
        manifest="$name.sha256" ;;
    *) echo "Unknown platform" >&2; exit 1 ;;
esac
read -r digest source < "$preview/$manifest"
# MSYS2 sha256sum prefixes binary filenames with an asterisk.
source=${source#\*}
[[ "$source" == "$name" && "$digest" =~ ^[a-f0-9]{64}$ ]] || exit 1
asset="Player-Qt-$version-$platform-$arch.${name##*.}"
mkdir "$out"
cp "$preview/$name" "$out/$asset"
cd "$out"
printf '%s *%s\n' "$digest" "$asset" > "$asset.sha256"
"${checksum[@]}" -c "$asset.sha256"
