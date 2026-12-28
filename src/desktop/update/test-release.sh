#!/usr/bin/env bash
# Test beta, candidate and stable feeds without touching the source version or creating a tag.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/update"
cp "$here"/{release-tag,release-notes,prepare-release,verify-release,language-file}.sh "$tmp/update/"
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

# The language detector comes from the newest release that has the right one, and nothing else gets in.
mkdir bin releases
cat > bin/gh <<'GH'
#!/usr/bin/env bash
# Answers like the releases API: a list of files, or the contents of one.
[[ $1 == api ]] || exit 1
echo "$*" >> "$GH_LOG"
request="$*"
if [[ $request == *assets/* ]]; then cat "$GH_FILES/${request##*assets/}"; else ls "$GH_FILES"; echo gone; fi
GH
chmod +x bin/gh
export GH_LOG="$tmp/requests" GH_FILES="$tmp/releases" GITHUB_REPOSITORY=example/player
echo detector > good
sum=$(sha256sum < good | cut -d ' ' -f 1)
printf '    Model detector{"detector", QUrl("https://example.com/v" VERSION "/player-languages.tar"), 9,\n        "%s", {}};\n' "$sum" > ModelCatalog.cpp
[[ $(bash update/language-file.sh --checksum) == "$sum" ]]
language() { PATH="$tmp/bin:$PATH" bash update/language-file.sh "$@"; }
reject language found
[[ ! -e found/player-languages.tar ]]
echo older > releases/1
reject language found
[[ ! -e found/player-languages.tar ]]
cp good releases/2
language found
cmp good found/player-languages.tar
# A file that's there already is used, unless it's damaged.
: > requests
language found
[[ ! -s requests ]]
echo damaged > found/player-languages.tar
language found
cmp good found/player-languages.tar
echo "nothing here" > ModelCatalog.cpp
reject language found
# The real catalog has a checksum for it.
cp "$here/../ModelCatalog.cpp" .
[[ $(bash update/language-file.sh --checksum) =~ ^[0-9a-f]{64}$ ]]
