#!/usr/bin/env bash
# Run from the MSYS2 toolchain used to build player.exe.
set -euo pipefail
exe=${1:?usage: stage-windows.sh path/to/player.exe fresh-output-directory}
out=${2:?provide a fresh output directory}
here=$(cd "$(dirname "$0")" && pwd)
bin="${MINGW_PREFIX:?run from the active MSYS2 toolchain}/bin"
mkdir "$out"
dir="$out/Player"
mkdir "$dir"
cp "$exe" "$dir/player.exe"
cp "$(dirname "$exe")"/{player-audio-thumbnail.dll,player-whisper.exe,whisper-LICENSE.txt,player-translate.exe,translate-LICENSE.txt,language-LICENSE.txt} "$dir/"
# On x64 each engine brings its ggml DLLs, found next to the helper, and one CPU variant per
# instruction level in its own folder.
engines=()
if [[ -d $(dirname "$exe")/whisper-cpu ]]; then
    # ggml names its own DLLs without MinGW's lib prefix.
    for library in whisper whisper-ggml whisper-ggml-base llama translate-ggml translate-ggml-base; do
        for file in "lib$library.dll" "$library.dll"; do
            [[ -f $(dirname "$exe")/$file ]] || continue
            cp "$(dirname "$exe")/$file" "$dir/"
            engines+=("$file")
            continue 2
        done
        echo "Missing $library.dll" >&2
        exit 1
    done
    cp -R "$(dirname "$exe")/whisper-cpu" "$(dirname "$exe")/translate-cpu" "$dir/"
    mapfile -t -O "${#engines[@]}" engines < <(cd "$dir" && printf '%s\n' whisper-cpu/*.dll translate-cpu/*.dll)
    # The GPU code, used when the graphics driver supports Vulkan.
    if [[ -d $(dirname "$exe")/whisper-gpu ]]; then
        cp -R "$(dirname "$exe")/whisper-gpu" "$(dirname "$exe")/translate-gpu" "$dir/"
        mapfile -t -O "${#engines[@]}" engines < <(cd "$dir" && printf '%s\n' whisper-gpu/*.dll translate-gpu/*.dll)
    fi
fi
cp "$here/VERSION.txt" "$dir/Player.version"
if [[ -f "$(dirname "$exe")/libchromaprint.dll" ]]; then
    cp "$(dirname "$exe")/libchromaprint.dll" "$dir/"
fi
cp "$bin/ffmpeg.exe" "$bin/ffprobe.exe" "$dir/"
"$bin/windeployqt6.exe" --release --no-translations --no-compiler-runtime --qmldir "$here" "$dir/player.exe"
# MSYS2's default Qt prefix looks outside the package for QML imports.
cat > "$dir/qt.conf" <<'CONF'
[Paths]
Prefix=.
Plugins=.
QmlImports=qml
CONF
# windeployqt can copy Mesa as opengl32.dll. That shadows Windows OpenGL
# and initializes the desktop before --headless --settings can isolate it.
if [[ -f "$dir/opengl32.dll" ]]; then
    mv "$dir/opengl32.dll" "$dir/opengl32sw.dll"
fi
# The ARM64 VM uses Mesa. Preserve native GL as the default elsewhere.
if [[ -f "$bin/libgallium_wgl.dll" ]]; then
    [[ -f "$dir/opengl32sw.dll" ]] || cp "$bin/opengl32.dll" "$dir/opengl32sw.dll"
    cp "$bin/libgallium_wgl.dll" "$dir/"
    cat > "$dir/Player-VM.cmd" <<'CMD'
@echo off
setlocal
set "QT_OPENGL=software"
set "GALLIUM_DRIVER=llvmpipe"
start "" "%~dp0player.exe" %*
CMD
fi
# windeployqt only collects Qt imports. Resolve transitive MSYS2 imports
# from this toolchain, never from System32 or the working directory.
mapfile -d '' files < <(find "$dir" -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0)
while (( ${#files[@]} )); do
    printf '%s\0' "${files[@]}" | xargs -0 "$bin/llvm-objdump.exe" -p |
        awk '/DLL Name:/ { sub(/\r$/, "", $3); print $3 }' | sort -fu > "$out/imports.txt"
    files=()
    while IFS= read -r lib; do
        [[ "${lib,,}" == opengl32.dll || -f "$dir/$lib" || ! -f "$bin/$lib" ]] && continue
        cp "$bin/$lib" "$dir/"
        files+=("$dir/$lib")
    done < "$out/imports.txt"
done
if [[ -n ${PLAYER_QT_WINDOWS_CERT_SHA1:-} ]]; then
    [[ $PLAYER_QT_WINDOWS_CERT_SHA1 =~ ^[[:xdigit:]]{40}$ ]] || { echo "Invalid signing certificate thumbprint" >&2; exit 2; }
    timestamp=${PLAYER_QT_WINDOWS_TIMESTAMP_URL:?provide the timestamp service for Authenticode}
    for binary in player.exe player-whisper.exe player-translate.exe player-audio-thumbnail.dll "${engines[@]}"; do
        path=$(cygpath -aw "$dir/$binary")
        MSYS2_ARG_CONV_EXCL='*' signtool.exe sign /sha1 "$PLAYER_QT_WINDOWS_CERT_SHA1" /fd SHA256 /tr "$timestamp" /td SHA256 "$path"
        MSYS2_ARG_CONV_EXCL='*' signtool.exe verify /pa "$path"
    done
fi
# The GPU code and playback load the Vulkan loader beside Player. A copy in System32 would hide
# one missing from the package, so CI moves that copy away before these checks.
if [[ -f /c/Windows/System32/vulkan-1.dll ]]; then echo "System32 has vulkan-1.dll"; else echo "System32 has no vulkan-1.dll"; fi
if [[ -d $dir/whisper-gpu ]]; then
    for engine in whisper translate; do
        imports=$("$bin/llvm-objdump.exe" -p "$dir/$engine-gpu/ggml-vulkan.dll")
        grep -qi 'DLL Name: vulkan-1\.dll' <<<"$imports" || { echo "$engine-gpu/ggml-vulkan.dll doesn't import vulkan-1.dll" >&2; exit 1; }
    done
    test -f "$dir/vulkan-1.dll" || { echo "vulkan-1.dll isn't beside Player" >&2; exit 1; }
fi
test -f "$dir/libomp.dll" || { echo "libomp.dll isn't beside Player" >&2; exit 1; }
for helper in player-whisper player-translate; do
    version=$(PATH="/c/Windows/System32:/c/Windows" "$dir/$helper.exe" --version 2>&1)
    echo "$version"
    grep -q "(CPU: .*OPENMP" <<<"$version"
    # The GPU code may find no device, but it must load.
    if grep -E 'failed to load .*-gpu' <<<"$version"; then exit 1; fi
done
cat > "$out/test-player" <<'RUN'
#!/usr/bin/bash
cd "$(dirname "$0")"
export PATH="/c/Windows/System32:/c/Windows"
unset QML_IMPORT_PATH QML2_IMPORT_PATH QT_PLUGIN_PATH
exec ./Player/player.exe "$@"
RUN
chmod +x "$out/test-player"
ffmpeg -nostdin -loglevel error -f lavfi -i 'testsrc2=size=640x360:rate=24:duration=15' \
    -c:v libx264 -preset ultrafast "$out/window-test.mp4"
"$out/test-player" --headless --settings "$(cygpath -am "$out/window-test.mp4")"
bash "$here/smoke.sh" "$out/test-player"
cd "$out"
powershell.exe -NoProfile -NonInteractive -Command 'Compress-Archive -Path Player -DestinationPath Player-local.zip -ErrorAction Stop'
sha256sum Player-local.zip > SHA256SUMS
