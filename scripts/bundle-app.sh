#!/bin/bash
# Make an existing Player.app portable across Macs without Homebrew.
set -euo pipefail
app="${1:?missing app path}"
python3 "$(dirname "$0")/bundle-dependencies.py" "$app"

# Every rewritten Mach-O needs a fresh signature, inside out.
identity="${PLAYER_SIGNING_IDENTITY:--}"
find "$app/Contents/Frameworks" "$app/Contents/Helpers" -type f -print0 |
    xargs -0 codesign --force --sign "$identity"
codesign --force --sign "$identity" "$app"
codesign --verify --deep --strict "$app"

"$app/Contents/Helpers/ffmpeg" -hide_banner -version >/dev/null
"$app/Contents/Helpers/ffprobe" -hide_banner -version >/dev/null
"$app/Contents/Helpers/fpcalc" -version >/dev/null
