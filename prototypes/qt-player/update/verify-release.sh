#!/usr/bin/env bash
# Check the downloaded matrix against the updater's exact asset names.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
version=$(cat "$here/VERSION.txt")
cd "${1:?provide a directory containing the release assets}"
shopt -s nullglob dotglob
files=(*)
expected=(macOS-arm64.zip Linux-arm64.deb Linux-x86_64.deb Windows-arm64.zip Windows-x86_64.zip)
if (( ${#files[@]} != 2 * ${#expected[@]} )); then
    echo "Expected five Qt packages and their five checksums" >&2
    exit 1
fi
for suffix in "${expected[@]}"; do
    file="Player-Qt-$version-$suffix"
    # Bind each digest to this file. A manifest naming a different package
    # could otherwise pass a plain sha256sum -c check.
    [[ -s "$file" && -f "$file.sha256" && $(cat "$file.sha256") == "$(sha256sum -b "$file")" ]] || {
        echo "Missing or incorrect Qt release asset or checksum for $file" >&2
        exit 1
    }
    echo "Verified $file"
done
