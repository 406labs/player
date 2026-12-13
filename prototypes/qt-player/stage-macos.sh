#!/bin/bash
# Local qualification only. Do not sign with a distribution identity or publish.
set -euo pipefail
source_app=${1:?usage: stage-macos.sh path/to/Player\ Qt.app empty-output-directory}
out=${2:?provide a fresh output directory}
here=$(cd "$(dirname "$0")" && pwd)
mkdir "$out"
app="$out/Player Qt.app"
ditto "$source_app" "$app"
helpers="$app/Contents/Helpers"
mkdir -p "$helpers"
for tool in ffmpeg ffprobe; do
    cp -L "$(command -v "$tool")" "$helpers/$tool"
    chmod u+w "$helpers/$tool"
done
install_name_tool -add_rpath "$(brew --prefix qtsvg)/lib" "$app/Contents/MacOS/Player Qt"
macdeployqt "$app" -qmldir="$here" -no-strip -no-codesign -libpath="$(brew --prefix)/lib" \
    -executable="$helpers/ffmpeg" -executable="$helpers/ffprobe"
python3 "$here/check-macos.py" "$app"
# macdeployqt rewrites the helpers' load paths. Sign the entire private test
# copy after deployment, including the modified helper executables.
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
PATH=/usr/bin:/bin "$helpers/ffmpeg" -version >/dev/null
PATH=/usr/bin:/bin "$helpers/ffprobe" -version >/dev/null
# The fixture generator uses the build tools. Restrict PATH for the app itself.
cat >"$out/test-player" <<'RUN'
#!/bin/bash
cd "$(dirname "$0")"
export PATH=/usr/bin:/bin
exec "./Player Qt.app/Contents/MacOS/Player Qt" "$@"
RUN
chmod +x "$out/test-player"
bash "$here/smoke.sh" "$out/test-player"
ditto -c -k --keepParent "$app" "$out/Player-Qt-local.zip"
(cd "$out" && shasum -a 256 Player-Qt-local.zip > SHA256SUMS)
