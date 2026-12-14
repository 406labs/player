#!/usr/bin/env bash
# Test both feeds without touching the source version or creating a tag.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/update"
cp "$here"/{release-tag,verify-release}.sh "$tmp/update/"
cd "$tmp"

asset() {
    echo "$1" > "$1"
    sha256sum -b "$1" > "$1.sha256"
}
reject() {
    if "$@" >/dev/null 2>&1; then
        echo "Unexpected success: $*" >&2
        exit 1
    fi
}

for version in 0.1.0-beta.4 0.5.0; do
    echo "$version" > VERSION.txt
    mkdir "$version"
    cd "$version"
    for suffix in macOS-arm64.zip Linux-arm64.deb Linux-x86_64.deb Windows-arm64.zip Windows-x86_64.zip; do
        asset "Player-Qt-$version-$suffix"
    done
    if [[ $version == 0.5.0 ]]; then
        [[ $(bash ../update/release-tag.sh) == v0.5.0 ]]
        reject bash ../update/verify-release.sh .
        asset "Player-$version-macOS-arm64.zip"
        bash ../update/verify-release.sh .
        echo damaged >> "Player-$version-macOS-arm64.zip"
    else
        [[ $(bash ../update/release-tag.sh) == qt-v0.1.0-beta.4 ]]
        bash ../update/verify-release.sh .
        asset "Player-$version-macOS-arm64.zip"
    fi
    reject bash ../update/verify-release.sh .
    cd ..
done
echo 0.5.0-beta.0 > VERSION.txt
reject bash update/release-tag.sh
