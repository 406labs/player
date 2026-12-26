#!/bin/bash
# Local qualification. Ad hoc unless a Developer ID is explicitly configured.
set -euo pipefail
source_app=${1:?usage: stage-macos.sh path/to/Player\ Dev.app empty-output-directory}
out=${2:?provide a fresh output directory}
here=$(cd "$(dirname "$0")" && pwd)
mkdir "$out"
app="$out/Player Dev.app"
# A locally opened build can have a Finder icon on the bundle directory.
# Only package the clean contents, never the developer's theme metadata.
mkdir "$app"
ditto "$source_app/Contents" "$app/Contents"
# The build leaves the Quick Look extension beside the app, so that running a development
# build doesn't add it to System Settings.
extension="$app/Contents/PlugIns/PlayerThumbnails.appex"
ditto "$(dirname "$source_app")/PlayerThumbnails.appex" "$extension"
helpers="$app/Contents/Helpers"
mkdir -p "$helpers"
for tool in ffmpeg ffprobe; do
    cp -L "$(command -v "$tool")" "$helpers/$tool"
    chmod u+w "$helpers/$tool"
done
install_name_tool -add_rpath "$(brew --prefix qtsvg)/lib" "$app/Contents/MacOS/Player Dev"
macdeployqt "$app" -qmldir="$here" -no-strip -no-codesign -libpath="$(brew --prefix)/lib" \
    -executable="$helpers/ffmpeg" -executable="$helpers/ffprobe" -executable="$helpers/player-whisper" -executable="$helpers/player-translate" \
    -executable="$extension/Contents/MacOS/PlayerThumbnails"
python3 "$here/check-macos.py" "$app"
# macdeployqt rewrites load paths. Sign after the last binary modification.
bash "$here/sign-macos.sh" "$app"
PATH=/usr/bin:/bin "$helpers/ffmpeg" -version >/dev/null
PATH=/usr/bin:/bin "$helpers/ffprobe" -version >/dev/null
PATH=/usr/bin:/bin "$helpers/player-whisper" --version
PATH=/usr/bin:/bin "$helpers/player-translate" --version
test -s "$app/Contents/Resources/whisper-LICENSE.txt"
test -s "$app/Contents/Resources/translate-LICENSE.txt"
# The fixture generator uses the build tools. Restrict PATH for the app itself.
cat >"$out/test-player" <<'RUN'
#!/bin/bash
cd "$(dirname "$0")"
export PATH=/usr/bin:/bin
exec "./Player Dev.app/Contents/MacOS/Player Dev" "$@"
RUN
chmod +x "$out/test-player"
bash "$here/smoke.sh" "$out/test-player"
ditto -c -k --keepParent "$app" "$out/Player-Dev-local.zip"
(cd "$out" && shasum -a 256 Player-Dev-local.zip > SHA256SUMS)
