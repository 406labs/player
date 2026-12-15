#!/usr/bin/env bash
# Recheck the qualified package before giving it the public updater filename.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
tag=$(bash "$here/update/release-tag.sh")
version=${tag#*v}
preview=${1:?provide a qualified preview directory}
# Absolute, because the Windows package is read after changing into the release directory.
preview=$(cd "$preview" && pwd)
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
    # prepare-successor-mac.sh publishes Player.app, the only macOS package.
    macOS) mkdir "$out"; exit 0 ;;
    Windows) name=Player-local.zip ;;
    Linux)
        name="player_${version/-/\~}_$debarch.deb"
        manifest="$name.sha256" ;;
    *) echo "Unknown platform" >&2; exit 1 ;;
esac
read -r digest source < "$preview/$manifest"
# MSYS2 sha256sum prefixes binary filenames with an asterisk.
source=${source#\*}
[[ "$source" == "$name" && "$digest" =~ ^[a-f0-9]{64}$ ]] || exit 1
asset="Player-$version-$platform-$arch.${name##*.}"
mkdir "$out"
cp "$preview/$name" "$out/$asset"
cd "$out"
printf '%s *%s\n' "$digest" "$asset" > "$asset.sha256"
"${checksum[@]}" -c "$asset.sha256"
if [[ $platform == Windows ]]; then
    # Installed copies update from the Windows Installer package of the same release.
    read -r digest source < "$preview/Player-local.msi.sha256"
    source=${source#\*}
    [[ "$source" == Player-local.msi && "$digest" =~ ^[a-f0-9]{64}$ ]] || exit 1
    package="Player-$version-$platform-$arch.msi"
    cp "$preview/$source" "$package"
    printf '%s *%s\n' "$digest" "$package" > "$package.sha256"
    "${checksum[@]}" -c "$package.sha256"
fi
