#!/usr/bin/env bash
# Check the downloaded matrix against the updater's exact asset names.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
tag=$(bash "$here/update/release-tag.sh")
version=${tag#*v}
cd "${1:?provide a directory containing the release assets}"
shopt -s nullglob dotglob
files=(*)
expected=()
for suffix in macOS-arm64.zip Linux-arm64.deb Linux-x86_64.deb Windows-arm64.zip Windows-x86_64.zip; do
    expected+=("Player-Qt-$version-$suffix")
done
# The Windows Installer package never used the Qt name.
expected+=("Player-$version-Windows-arm64.msi" "Player-$version-Windows-x86_64.msi")
if [[ $tag == v* ]]; then
    expected+=("Player-$version-macOS-arm64.zip" "Player-$version-macOS-arm64.dmg")
fi
if (( ${#files[@]} != 2 * ${#expected[@]} )); then
    echo "Expected ${#expected[@]} packages and matching checksums for $tag" >&2
    exit 1
fi
for file in "${expected[@]}"; do
    # Bind each digest to this file. A manifest naming a different package
    # could otherwise pass a plain sha256sum -c check.
    [[ -s "$file" && -f "$file.sha256" && $(cat "$file.sha256") == "$(sha256sum -b "$file")" ]] || {
        echo "Missing or incorrect Qt release asset or checksum for $file" >&2
        exit 1
    }
    echo "Verified $file"
done
