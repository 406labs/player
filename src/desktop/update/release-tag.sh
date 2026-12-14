#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
version=$(tr -d '\r' < "$here/VERSION.txt")
[[ $version =~ ^(0|[1-9][0-9]{0,7})\.(0|[1-9][0-9]{0,7})\.(0|[1-9][0-9]{0,7})(-(beta|rc)\.[1-9][0-9]{0,7})?$ ]] || exit 1
if [[ $version == *-beta.* ]]; then
    echo "qt-v$version"
else
    echo "v$version"
fi
