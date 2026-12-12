#!/bin/bash
# Build a self-contained AppImage of Player for this machine's architecture (x86_64 or aarch64).
# Usage: scripts/package-appimage.sh <version>   (for example 0.2.0)
#
# Build on the oldest distro the AppImage should support (Ubuntu 24.04): it links
# against that glibc. GTK, libadwaita, libmpv and their dependencies are bundled;
# GL, EGL, Wayland and X11 come from the host, as AppImage expects. ffmpeg (for the
# history frames) is bundled beside Player, where the app looks for it first.
set -euo pipefail
cd "$(dirname "$0")/.."
version="${1:?usage: scripts/package-appimage.sh <version>}"
arch="$(uname -m)"
tools=".build/appimage-tools"
appdir=".build/AppDir"
name="Player-$version-Linux-$arch"

./scripts/build-linux.sh release --static-swift-stdlib
binary="$(swift build -c release --show-bin-path)/Player"

mkdir -p "$tools"
fetch() { [ -x "$tools/$1" ] || { curl -fsSL --retry 3 -o "$tools/$1" "$2"; chmod +x "$tools/$1"; }; }
fetch linuxdeploy "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-$arch.AppImage"
# Pinned so the plugin's requirements can't change between releases. It needs dpkg-dev.
gtk_plugin_commit=7a3fbc31a9e5075073ff8790f26effbac5f84453
fetch linuxdeploy-plugin-gtk.sh "https://raw.githubusercontent.com/linuxdeploy/linuxdeploy-plugin-gtk/$gtk_plugin_commit/linuxdeploy-plugin-gtk.sh"

rm -rf "$appdir" "dist/$name.AppImage"
mkdir -p dist "$appdir/usr/share/doc/ffmpeg" "$appdir/usr/share/doc/libchromaprint-tools"
# ffmpeg, ffprobe and fpcalc (history frames, intro and outro detection) ship with their licenses;
# ffprobe comes from the ffmpeg package.
ffmpeg_bin="$(command -v ffmpeg)"
ffprobe_bin="$(command -v ffprobe)"
fpcalc_bin="$(command -v fpcalc)"
cp /usr/share/doc/ffmpeg/copyright "$appdir/usr/share/doc/ffmpeg/copyright"
cp /usr/share/doc/libchromaprint-tools/copyright "$appdir/usr/share/doc/libchromaprint-tools/copyright"
# Containers and CI runners usually lack FUSE.
export APPIMAGE_EXTRACT_AND_RUN=1
export DEPLOY_GTK_VERSION=4
export LINUXDEPLOY_OUTPUT_VERSION="$version"
export PATH="$PWD/$tools:$PATH"
OUTPUT="dist/$name.AppImage" linuxdeploy --appdir "$appdir" \
    --executable "$binary" \
    --executable "$ffmpeg_bin" \
    --executable "$ffprobe_bin" \
    --executable "$fpcalc_bin" \
    --desktop-file Support/linux/app.player.Player.desktop \
    --icon-file Support/linux/app.player.Player.svg \
    --plugin gtk --output appimage

# The packaged app must start, and load its bundled libmpv, on its own.
"dist/$name.AppImage" --version
# The bundled tools must run from the AppDir using only the libraries bundled with them.
env -u LD_LIBRARY_PATH "$appdir/usr/bin/ffmpeg" -version > /dev/null
env -u LD_LIBRARY_PATH "$appdir/usr/bin/ffprobe" -version > /dev/null
env -u LD_LIBRARY_PATH "$appdir/usr/bin/fpcalc" -version > /dev/null
test -s "$appdir/usr/share/doc/ffmpeg/copyright"
test -s "$appdir/usr/share/doc/libchromaprint-tools/copyright"
(cd dist && sha256sum "$name.AppImage" > "$name.AppImage.sha256")
ls -lh "dist/$name.AppImage"
