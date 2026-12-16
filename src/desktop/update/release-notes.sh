#!/usr/bin/env bash
# Print RELEASES.md's section for VERSION.txt, without its heading. Fails if there is none.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
tag=$(bash "$here/update/release-tag.sh")
notes=$(tr -d '\r' < "$here/RELEASES.md" | awk -v version="${tag#v}" '
    /^## / { found = $2 == version; next }
    found')
[[ -n ${notes//[[:space:]]/} ]] || { echo "Add a section for ${tag#v} to RELEASES.md" >&2; exit 1; }
echo "$notes"
