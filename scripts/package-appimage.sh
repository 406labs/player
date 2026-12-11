#!/bin/bash
# Build a self-contained x86_64 AppImage of Player.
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
mkdir -p dist "$appdir/usr/share/doc/ffmpeg"
# ffmpeg is built with GPL components, so its license ships with it.
ffmpeg_bin="$(command -v ffmpeg)"
cp /usr/share/doc/ffmpeg/copyright "$appdir/usr/share/doc/ffmpeg/copyright"
# Containers and CI runners usually lack FUSE.
export APPIMAGE_EXTRACT_AND_RUN=1
export DEPLOY_GTK_VERSION=4
export LINUXDEPLOY_OUTPUT_VERSION="$version"
export PATH="$PWD/$tools:$PATH"
OUTPUT="dist/$name.AppImage" linuxdeploy --appdir "$appdir" \
    --executable "$binary" \
    --executable "$ffmpeg_bin" \
    --desktop-file Support/linux/app.player.Player.desktop \
    --icon-file Support/linux/app.player.Player.svg \
    --plugin gtk --output appimage

# The packaged app must start, and load its bundled libmpv, on its own.
"dist/$name.AppImage" --version
# The bundled ffmpeg must run from the AppDir using only the libraries bundled with it.
env -u LD_LIBRARY_PATH "$appdir/usr/bin/ffmpeg" -version | head -n 1
test -s "$appdir/usr/share/doc/ffmpeg/copyright"
(cd dist && sha256sum "$name.AppImage" > "$name.AppImage.sha256")
ls -lh "dist/$name.AppImage"
