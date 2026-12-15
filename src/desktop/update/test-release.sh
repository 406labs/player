#!/usr/bin/env bash
# Test beta, candidate and stable feeds without touching the source version or creating a tag.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/update"
cp "$here"/{release-tag,prepare-release,verify-release}.sh "$tmp/update/"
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

for version in 0.1.0-beta.4 1.0.0-rc.1 1.0.0; do
    echo "$version" > VERSION.txt
    mkdir "preview-$version"
    deb="player-qt-preview_$(echo "$version" | tr '-' '~')_arm64.deb"
    (cd "preview-$version" && asset "$deb")
    bash update/prepare-release.sh "preview-$version" Linux ARM64 "$version"
    cd "$version"
    for suffix in macOS-arm64.zip Linux-x86_64.deb Windows-x86_64.zip; do
        asset "Player-Qt-$version-$suffix"
    done
    asset "Player-$version-Windows-x86_64.msi"
    # Windows releases carry the portable ZIP and the Windows Installer package.
    # Run from the parent with relative paths, as the release workflow does.
    mkdir "../windows-$version"
    (cd "../windows-$version" && asset PlayerQt-local.zip && mv PlayerQt-local.zip.sha256 SHA256SUMS)
    (cd .. && reject bash update/prepare-release.sh "windows-$version" Windows ARM64 "missing-$version")
    (cd "../windows-$version" && asset Player-local.msi)
    (cd .. && bash update/prepare-release.sh "windows-$version" Windows ARM64 "packaged-$version")
    mv "../packaged-$version"/* .
    if [[ $version != *-beta.* ]]; then
        [[ $(bash ../update/release-tag.sh) == "v$version" ]]
        reject bash ../update/verify-release.sh .
        asset "Player-$version-macOS-arm64.zip"
        reject bash ../update/verify-release.sh .
        asset "Player-$version-macOS-arm64.dmg"
        bash ../update/verify-release.sh .
        echo damaged >> "Player-$version-macOS-arm64.dmg"
        reject bash ../update/verify-release.sh .
        asset "Player-$version-macOS-arm64.dmg"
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
for invalid in 1.0.0-beta.0 1.0.0-rc.0 1.0.0-rc.01 1.0.0-rc 1.0.0-rc.1.2 1.0.0-dev.1; do
    echo "$invalid" > VERSION.txt
    reject bash update/release-tag.sh
done
