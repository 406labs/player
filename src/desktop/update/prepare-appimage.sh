#!/usr/bin/env bash
# Build, test and package Player as an AppImage for this machine's architecture.
# Run as root in a disposable ubuntu:24.04 container. Its glibc, 2.39, is the oldest
# the AppImage supports. From the repository root:
#   docker run --rm -v "$PWD:/player" -w /player/src/desktop ubuntu:24.04 bash update/prepare-appimage.sh appimage
# Further arguments go to CMake. Without -DPLAYER_DEV_BUILD=OFF the AppImage is Player Dev.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
out=${1:?usage: prepare-appimage.sh fresh-output-directory [cmake options...]}
shift
if [[ -e "$out" ]]; then echo "Output directory already exists" >&2; exit 2; fi
. /etc/os-release
[[ "$ID $VERSION_ID" == "ubuntu 24.04" ]] || { echo "Build in an ubuntu:24.04 container" >&2; exit 2; }
version=$(tr -d '[:space:]' < "$here/VERSION.txt")

qt=6.10.3
mpv=0.41.0
mpv_sha256=ee21092a5ee427353392360929dc64645c54479aefdb5babc5cfbb5fad626209
libva=2.24.1
libva_sha256=eec6050b52876f229bd35e9df17cd31a06785e18e6f7990c445b584628483d67
linuxdeploy=1-alpha-20251107-1
runtime=20251108
case "$(uname -m)" in
    x86_64) arch=x86_64; qthost=linux; qtarch=linux_gcc_64
        linuxdeploy_sha256=c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
        runtime_sha256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d ;;
    aarch64) arch=arm64; qthost=linux_arm64; qtarch=linux_gcc_arm64
        linuxdeploy_sha256=620095110d693282b8ebeb244a95b5e911cf8f65f76c88b4b47d16ae6346fcff
        runtime_sha256=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444 ;;
    *) echo "Unsupported architecture" >&2; exit 2 ;;
esac

export DEBIAN_FRONTEND=noninteractive
bash "$here/update/apt-update.sh"
# mpv's codecs and outputs, the XCB libraries Qt's binaries expect, then the test tools.
dependencies=(
    build-essential ca-certificates cmake curl file meson patchelf pkg-config python3-venv squashfs-tools
    ffmpeg libavcodec-dev libavdevice-dev libavfilter-dev libavformat-dev libswresample-dev libswscale-dev
    libass-dev libplacebo-dev libchromaprint-dev libsecret-tools libssl3t64
    libasound2-dev libpulse-dev libdisplay-info-dev libdrm-dev libegl-dev libffmpeg-nvenc-dev libgbm-dev
    libgl-dev liblcms2-dev libuchardet-dev libwayland-dev libx11-dev libx11-xcb-dev libxcb-dri3-dev libxext-dev libxfixes-dev libxkbcommon-dev
    libxpresent-dev libxrandr-dev libxss-dev wayland-protocols
    libdbus-1-3 libfontconfig1 libglib2.0-0t64 libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1
    libxcb-randr0 libxcb-render-util0 libxcb-shape0 libxcb-xinerama0 libxcb-xkb1 libxkbcommon-x11-0
    dbus-daemon fonts-dejavu-core libgl1-mesa-dri xauth xvfb
)
# A signed index can list packages that security.ubuntu.com still returns 404 for.
# Retry downloads only, keeping noble-security and Ubuntu's signing keys intact.
sources=/etc/apt/sources.list.d/ubuntu.sources
if [[ -f /.dockerenv && -f $sources ]] && grep -Fq '://security.ubuntu.com/' "$sources" &&
   ! apt-get install -y --no-install-recommends --download-only "${dependencies[@]}"; then
    echo "::warning::AppImage dependency download failed. Retrying with Ubuntu's Azure mirror."
    sed -i 's|://security\.ubuntu\.com/|://azure.archive.ubuntu.com/|g' "$sources"
    apt-get update --error-on=any
fi
apt-get install -y --no-install-recommends "${dependencies[@]}"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
fetch() {
    curl --fail --silent --show-error --location --proto =https --retry 3 -o "$work/$1" "$2"
    echo "$3  $work/$1" | sha256sum --check
}
github=https://github.com
fetch mpv.tar.gz "$github/mpv-player/mpv/archive/refs/tags/v$mpv.tar.gz" $mpv_sha256
fetch libva.tar.bz2 "$github/intel/libva/releases/download/$libva/libva-$libva.tar.bz2" $libva_sha256
fetch linuxdeploy "$github/linuxdeploy/linuxdeploy/releases/download/$linuxdeploy/linuxdeploy-$(uname -m).AppImage" $linuxdeploy_sha256
fetch runtime "$github/AppImage/type2-runtime/releases/download/$runtime/runtime-$(uname -m)" $runtime_sha256
chmod +x "$work/linuxdeploy"
tar -xf "$work/mpv.tar.gz" -C "$work"
tar -xf "$work/libva.tar.bz2" -C "$work"

python3 -m venv "$work/venv"
"$work/venv/bin/pip" install --quiet --require-hashes -r "$here/update/appimage-requirements.txt"
# aqt writes a log to the current folder. Qt's mirrors time out now and then.
for attempt in 1 2 3; do
    (cd "$work" && venv/bin/aqt install-qt $qthost desktop $qt $qtarch --outputdir "$work/qt" --timeout 60 \
        --archives qtbase qtdeclarative qtsvg qtwayland icu) && break
    if [[ $attempt == 3 ]]; then exit 1; fi
    rm -rf "$work/qt"
done
qtdir=$(echo "$work/qt/$qt"/*)
deps=$work/deps
export PKG_CONFIG_PATH="$deps/lib/pkgconfig" LD_LIBRARY_PATH="$deps/lib:$qtdir/lib"

# libva loads video drivers no newer than itself, and they come from the user's distribution.
# Look where Debian, Fedora, openSUSE and Arch keep them.
multiarch=$(dpkg-architecture -qDEB_HOST_MULTIARCH)
meson setup "$work/build-libva" "$work/libva-$libva" --prefix "$deps" --libdir lib --buildtype release \
    -Dwith_glx=no -Dwith_x11=yes -Dwith_wayland=yes "-Ddriverdir=/usr/lib/$multiarch/dri:/usr/lib64/dri:/usr/lib64/dri-nonfree:/usr/lib64/dri-freeworld:/usr/lib/dri"
meson install -C "$work/build-libva"
# 24.04's mpv is older than the 0.38 Player needs. PulseAudio output also reaches PipeWire,
# whose own client library needs plugins from the same build.
meson setup "$work/build-mpv" "$work/mpv-$mpv" --prefix "$deps" --libdir lib --buildtype release \
    -Dlibmpv=true -Dcplayer=false -Dbuild-date=false -Dauto_features=disabled \
    -Dalsa=enabled -Dpulse=enabled -Diconv=enabled -Dlcms2=enabled -Duchardet=enabled -Dzlib=enabled \
    -Dgl=enabled -Dplain-gl=enabled -Degl=enabled -Dx11=enabled -Degl-x11=enabled -Dwayland=enabled -Degl-wayland=enabled \
    -Ddrm=enabled -Dgbm=enabled -Dvaapi=enabled -Dvaapi-drm=enabled -Dvaapi-x11=enabled -Dvaapi-wayland=enabled \
    -Dcuda-hwaccel=enabled -Dcuda-interop=enabled
meson install -C "$work/build-mpv"

build=$work/build
cmake -S "$here" -B "$build" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON "-DCMAKE_PREFIX_PATH=$qtdir;$deps" "$@"
cmake --build "$build" --parallel "$(nproc)"
ctest --test-dir "$build" --output-on-failure

app=$work/AppDir
mkdir -p "$app/usr/bin" "$app/usr/plugins" "$app/usr/qml" "$app/usr/share/player"
cp "$build/player" "$(command -v ffmpeg)" "$(command -v ffprobe)" "$(command -v secret-tool)" "$app/usr/bin/"
# The build generates the launcher, which names a build made from source Player Dev.
entry=("$build"/launcher/*.desktop)
[[ ${#entry[@]} == 1 ]]
id=$(basename "${entry[0]}" .desktop)
cp "${entry[0]}" "$app/"
cp "$build/player.png" "$app/$id.png"
# Player copies these into the user's app menu.
cp "${entry[0]}" "$build/player.png" "$here/linux/player_emblem.py" "$app/usr/share/player/"
ln -s "$id.png" "$app/.DirIcon"
ln -s usr/bin/player "$app/AppRun"
printf '[Paths]\nPrefix=..\n' > "$app/usr/bin/qt.conf"
for plugin in imageformats platforminputcontexts tls xcbglintegrations \
              wayland-decoration-client wayland-graphics-integration-client wayland-shell-integration; do
    cp -R "$qtdir/plugins/$plugin" "$app/usr/plugins/"
done
mkdir "$app/usr/plugins/platforms" "$app/usr/plugins/platformthemes"
cp "$qtdir/plugins/platforms/"libq{minimal,offscreen,wayland,xcb}.so "$app/usr/plugins/platforms/"
cp "$qtdir/plugins/platformthemes/libqxdgdesktopportal.so" "$app/usr/plugins/platformthemes/"
"$qtdir/libexec/qmlimportscanner" -rootPath "$here" -importPath "$qtdir/qml" > "$work/imports.json"
python3 - "$work/imports.json" "$qtdir/qml" "$app/usr/qml" <<'PY'
import json, pathlib, shutil, sys
imports, source, target = json.load(open(sys.argv[1])), *map(pathlib.Path, sys.argv[2:])
for entry in imports:
    path = pathlib.Path(entry.get("path", ""))
    if source not in path.parents:
        continue
    # Nested modules are listed on their own.
    shutil.copytree(path, target / path.relative_to(source), dirs_exist_ok=True,
                    ignore=lambda folder, names: [n for n in names if (pathlib.Path(folder, n) / "qmldir").is_file()])
PY
arguments=()
while read -r directory; do arguments+=(--deploy-deps-only "$directory"); done \
    < <(find "$app/usr/plugins" "$app/usr/qml" -name '*.so' -printf '%h\n' | sort -u)
# Qt opens OpenSSL by name, so nothing links to it. linuxdeploy expects JACK and libusb on
# every system, but FFmpeg doesn't start without them and some desktops have neither.
lib=/usr/lib/$multiarch
APPIMAGE_EXTRACT_AND_RUN=1 "$work/linuxdeploy" --appdir "$app" --deploy-deps-only "$app/usr/bin" "${arguments[@]}" \
    --library "$lib/libssl.so.3" --library "$lib/libcrypto.so.3" \
    --library "$lib/libjack.so.0" --library "$lib/libusb-1.0.so.0"
doc=$app/usr/share/doc
mkdir -p "$doc/player" "$doc/mpv" "$doc/libva"
cp "$here/../../LICENSE" "$doc/player/"
cp "$work/mpv-$mpv"/{Copyright,LICENSE.GPL,LICENSE.LGPL} "$doc/mpv/"
cp "$work/libva-$libva/COPYING" "$doc/libva/"

mkdir "$out"
out=$(cd "$out" && pwd)
name=Player-$version-Linux-$arch.AppImage
mksquashfs "$app" "$work/image" -root-owned -noappend -no-progress -comp zstd -Xcompression-level 19 -b 1M
cat "$work/runtime" "$work/image" > "$out/$name"
chmod 755 "$out/$name"
(cd "$out" && sha256sum -b "$name" > "$name.sha256")
ls -lh "$out/$name"
