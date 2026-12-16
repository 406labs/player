#!/usr/bin/env bash
# Test beta, candidate and stable feeds without touching the source version or creating a tag.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/update"
cp "$here"/{release-tag,release-notes,prepare-release,verify-release}.sh "$tmp/update/"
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
    [[ $(bash update/release-tag.sh) == "v$version" ]]
    mkdir "preview-$version" "windows-$version" "mac-$version"
    deb="player_$(echo "$version" | tr '-' '~')_arm64.deb"
    (cd "preview-$version" && asset "$deb")
    bash update/prepare-release.sh "preview-$version" Linux ARM64 "$version"
    # Windows releases carry the portable ZIP and the Windows Installer package.
    (cd "windows-$version" && asset Player-local.zip && mv Player-local.zip.sha256 SHA256SUMS)
    reject bash update/prepare-release.sh "windows-$version" Windows ARM64 "missing-$version"
    (cd "windows-$version" && asset Player-local.msi)
    bash update/prepare-release.sh "windows-$version" Windows ARM64 "packaged-$version"
    mv "packaged-$version"/* "$version/"
    # macOS publishes only Player.app, from prepare-successor-mac.sh.
    bash update/prepare-release.sh "mac-$version" macOS ARM64 "mac-out-$version"
    [[ -z $(ls -A "mac-out-$version") ]]
    cd "$version"
    # prepare-appimage.sh names its own packages.
    for suffix in Linux-x86_64.deb Linux-arm64.AppImage Linux-x86_64.AppImage Windows-x86_64.zip Windows-x86_64.msi macOS-arm64.zip; do
        asset "Player-$version-$suffix"
    done
    reject bash ../update/verify-release.sh .
    asset "Player-$version-macOS-arm64.dmg"
    bash ../update/verify-release.sh .
    echo damaged >> "Player-$version-macOS-arm64.dmg"
    reject bash ../update/verify-release.sh .
    asset "Player-$version-macOS-arm64.dmg"
    bash ../update/verify-release.sh .
    asset "Player-Qt-$version-Windows-arm64.zip"
    reject bash ../update/verify-release.sh .
    cd ..
done
# The draft release opens with this version's notes, and can't be prepared without them.
printf '# Title\n\n## 1.1.0 (2027-01-02)\n\n### New\n\n- One\n\n## 1.0.0-rc.1 (2027-01-01)\n\n- Two\n\n## 0.9.0 (2026-12-31)\n' > RELEASES.md
echo 1.1.0 > VERSION.txt
[[ $(bash update/release-notes.sh) == *$'### New\n\n- One' && $(bash update/release-notes.sh) != *Two* ]]
echo 1.0.0-rc.1 > VERSION.txt
[[ $(bash update/release-notes.sh) == *"- Two" ]]
for missing in 1.0.0 0.9.0; do
    echo "$missing" > VERSION.txt
    reject bash update/release-notes.sh
done
for invalid in 1.0.0-beta.0 1.0.0-rc.0 1.0.0-rc.01 1.0.0-rc 1.0.0-rc.1.2 1.0.0-dev.1; do
    echo "$invalid" > VERSION.txt
    reject bash update/release-tag.sh
done
