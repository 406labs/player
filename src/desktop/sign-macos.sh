#!/usr/bin/env bash
# Sign only the staged preview, working from its nested code outwards.
set -euo pipefail
app=${1:?provide the staged Player Dev.app or Player.app}
executable=$(/usr/libexec/PlistBuddy -c "Print :CFBundleExecutable" "$app/Contents/Info.plist")
[[ -x "$app/Contents/MacOS/$executable" && -x "$app/Contents/Helpers/ffprobe" ]] || exit 2
identity=${PLAYER_QT_MAC_SIGN_IDENTITY:--}
flags=(--force --sign "$identity")
if [[ "$identity" != - ]]; then
    flags+=(--timestamp --options runtime)
fi
while IFS= read -r -d '' library; do
    codesign "${flags[@]}" "$library"
done < <(find "$app/Contents" -depth -type f -name '*.dylib' -print0)
# Development builds have no Quick Look extension. check-macos.py requires it in the others.
extension="$app/Contents/PlugIns/PlayerThumbnails.appex"
if [[ -d "$extension" ]]; then
    codesign "${flags[@]}" --entitlements "$(dirname "$0")/macos/Thumbnails.entitlements" "$extension"
fi
for item in "$app"/Contents/Frameworks/*.framework "$app"/Contents/Helpers/{ffmpeg,ffprobe,player-whisper,player-translate,PlayerMediaKey.app} "$app"; do
    codesign "${flags[@]}" "$item"
done
codesign --verify --deep --strict "$app"
if [[ "$identity" != - ]]; then
    codesign --verify --deep --strict -R='anchor apple generic and certificate leaf[field.1.2.840.113635.100.6.1.13] exists' "$app"
fi
