#!/usr/bin/env bash
# Local qualification for the Qt preview. Never installs or publishes a package.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
build=${1:?usage: qualify.sh build-directory fresh-output-directory [cmake options...]}
out=${2:?provide a fresh output directory}
shift 2
if [[ -e "$out" ]]; then echo "Output directory already exists" >&2; exit 2; fi
# Always run the full regression suite before an optional extended run.
duration=${PLAYER_QT_SOAK_SECONDS:-}
unset PLAYER_QT_SOAK_SECONDS
platform=$(uname -s)
options=(-DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON)
case "$platform" in
    Darwin) options+=(-DPLAYER_QT_MAC_BUNDLE=ON "-DCMAKE_PREFIX_PATH=$(brew --prefix)") ;;
    Linux) ;;
    MINGW*|MSYS*|CLANG*)
        options+=(-G Ninja -DCMAKE_CXX_COMPILER=clang++ "-DCMAKE_PREFIX_PATH=$(cygpath -m "${MINGW_PREFIX:?Use MSYS2 CLANGARM64}")")
        export QT_OPENGL=software GALLIUM_DRIVER=llvmpipe QT_FORCE_STDERR_LOGGING=1 ;;
    *) echo "Unsupported platform $platform" >&2; exit 2 ;;
esac
cmake -S "$here" -B "$build" "${options[@]}" "$@"
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-3}"
# The tests keep their files and settings in their own temporary folders, so they run side by side.
ctest --test-dir "$build" --output-on-failure --parallel "${CTEST_PARALLEL_LEVEL:-4}"
test_command=(bash "$here/smoke.sh" "$out/test-player")
case "$platform" in
    Darwin)
        bash "$here/stage-macos.sh" "$build/Player Dev.app" "$out"
        (cd "$out" && shasum -a 256 -c SHA256SUMS) ;;
    Linux)
        mkdir "$out"
        cpack --config "$build/CPackConfig.cmake" -G DEB -B "$out"
        (cd "$out" && sha256sum --check ./*.deb.sha256)
        recommends=$(dpkg-deb -f "$out"/*.deb Recommends)
        depends=$(dpkg-deb -f "$out"/*.deb Depends)
        for package in libsecret-tools gst-video-thumbnailer gst-audio-thumbnailer python3-nautilus; do
            grep -Eq "(^|, *)$package([ ,]|$)" <<<"$recommends"
        done
        grep -Eq '(^|, *)libgomp1([ ,]|$)' <<<"$depends" || { echo "The package doesn't ask for OpenMP's library" >&2; exit 1; }
        if grep -Eq '(^|, *)libsecret-tools([ ,]|$)' <<<"$depends"; then
            echo "libsecret-tools must remain optional for in-app updates" >&2
            exit 1
        fi
        if [[ -n ${PLAYER_QT_DEB_SIGN_KEY:-} ]]; then
            for package in "$out"/*.deb; do
                gpg --batch --local-user "$PLAYER_QT_DEB_SIGN_KEY" --armor --detach-sign "$package"
                gpg --batch --verify "$package.asc" "$package"
            done
        fi
        dpkg-deb -x "$out"/*.deb "$out/extracted"
        "$out/extracted/usr/bin/player-whisper" --version | grep "(CPU: .*OPENMP"
        "$out/extracted/usr/bin/player-translate" --version | grep "(CPU: .*OPENMP"
        grep -Fq llama.cpp "$out/extracted/usr/share/doc/player/copyright"
        grep -Fq whisper.cpp "$out/extracted/usr/share/doc/player/copyright"
        test_command=(xvfb-run -a bash "$here/smoke.sh" "$out/extracted/usr/bin/player")
        "${test_command[@]}"
        if [[ ${PLAYER_QT_TEST_WAYLAND:-0} == 1 ]]; then
            bash "$here/smoke-wayland.sh" "$out/extracted/usr/bin/player"
        fi ;;
    *)
        bash "$here/stage-windows.sh" "$build/player.exe" "$out"
        (cd "$out" && sha256sum --check SHA256SUMS) ;;
esac
if [[ -n "$duration" ]]; then
    PLAYER_QT_SOAK_SECONDS="$duration" "${test_command[@]}"
fi
