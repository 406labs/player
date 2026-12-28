#!/usr/bin/env bash
# Put the language detector that this version of Player downloads into a folder. It comes from
# the newest release that has it, unless the folder has it already. Draft releases count too,
# but only a token that may write to the repository's contents can see them.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
name=player-languages.tar
sum=$(grep -A 1 "/$name\"" "$here/ModelCatalog.cpp" | grep -oE '[0-9a-f]{64}' || true)
[[ $sum =~ ^[0-9a-f]{64}$ ]] || { echo "ModelCatalog.cpp doesn't have one checksum for $name" >&2; exit 1; }
if [[ ${1:-} == --checksum ]]; then echo "$sum"; exit; fi
mkdir -p "${1:?provide a folder}"
cd "$1"
right() { [[ -f $name && $(sha256sum -b "$name") == "$sum *$name" ]]; }
if ! right; then
    releases="repos/${GITHUB_REPOSITORY:?}/releases"
    assets=$(gh api --paginate "$releases?per_page=100" \
        --jq ".[].assets[] | select(.name == \"$name\" and (.digest == null or .digest == \"sha256:$sum\")) | .id")
    for asset in $assets; do
        # Another release may have it if this one doesn't answer.
        gh api -H "Accept: application/octet-stream" "$releases/assets/$asset" > "$name" || continue
        if right; then break; fi
    done
fi
right || {
    rm -f "$name"
    echo "No release has the $name with the checksum $sum. Attach it to a draft release, see BETA.md." >&2
    exit 1
}
echo "Verified $name"
