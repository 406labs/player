#!/usr/bin/env bash
# Build, test and package Player as an AppImage for this machine's architecture.
# Run as root in a disposable Ubuntu container: ubuntu:22.04 on x86_64 and ubuntu:24.04
# on ARM64, whose Qt binaries need glibc 2.38. The container's glibc, 2.35 or 2.39, is
# the oldest the AppImage supports. From the repository root on x86_64:
#   docker run --rm -v "$PWD:/player" -w /player/src/desktop ubuntu:22.04 bash update/prepare-appimage.sh appimage
# Further arguments go to CMake. Without -DPLAYER_DEV_BUILD=OFF the AppImage is Player Dev.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
out=${1:?usage: prepare-appimage.sh fresh-output-directory [cmake options...]}
shift
if [[ -e "$out" ]]; then echo "Output directory already exists" >&2; exit 2; fi
version=$(tr -d '[:space:]' < "$here/VERSION.txt")

qt=6.10.3
mpv=0.41.0
mpv_sha256=ee21092a5ee427353392360929dc64645c54479aefdb5babc5cfbb5fad626209
# 22.04's FFmpeg 4.4 and libplacebo 4.192 are older than mpv supports. Follow FFmpeg's
# security releases on its 8.1 branch.
ffmpeg=8.1.4
ffmpeg_sha256=8155bdaf6640bfcec206d543a152832d1737a225eb64edf7d9e4f912f0f04bac
# FFmpeg 8.1 needs a newer dav1d than 22.04's 0.9.
dav1d=1.5.5
dav1d_sha256=ca96b1d0ba3f01f55de7231d775892b64994ba061aaeeaaa4f662a390b3abf9e
libplacebo=7.387.0
libplacebo_sha256=f9e62d3774a9c4cfd198ec3abaa88294aaade2e31c04d5ab02bcf4abc98b1df5
libdisplay_info=0.4.0
libdisplay_info_sha256=43b180baa143e2035654759d84e2b2f5ee77d5fe817c423838c7fe59c0d68459
# 22.04's chromaprint links FFmpeg 4.4.
chromaprint=1.6.2
chromaprint_sha256=d54ada62c16b2db396d3251ec54fc7a58909c163131a1cfcf7fa6407dbc14360
# FFmpeg libraries that 22.04 lacks: RIST streams, JPEG XL with its Highway SIMD
# library, and Intel Quick Sync on x86_64.
librist=0.2.21
librist_sha256=5c0f9f9327c0947eedd965016f9c4987cdf96e621153c74da38d8dc40c65deb2
libjxl=0.13.0
libjxl_sha256=24d18c9af2d1f5a17730b3f8d3f70a5c16e5ac303f5d9d5fe9dc00cf7ca82af2
highway=1.4.0
highway_sha256=36f672ab48ddb3c8555e9e89e16fe400cd7d16c6eb455a1a3d0c146a63ababdc
libvpl=2.17.0
libvpl_sha256=4de3e2faf1e8307fb282e4a43f443191810f6a6b0a484fffa7995ba1c814c6ec
# Headers and protocols for mpv's build only. The AppImage uses the system's libwayland.
wayland=1.21.0
wayland_sha256=6dc64d7fc16837a693a51cfdb2e568db538bfdc9f457d4656285bb9594ef11ac
wayland_protocols=1.47
wayland_protocols_sha256=5fd4349bcbc9bab9a46f8cf77d1f434296a7a052c87440a094f63fcf62a58e20
# FFmpeg loads NVIDIA's decoder and encoder through these headers. 24.04 has the same version.
nv_codec_headers=12.1.14.0
nv_codec_headers_sha256=62b30ab37e4e9be0d0c5b37b8fee4b094e38e570984d56e1135a6b6c2c164c9f
libva=2.24.1
libva_sha256=eec6050b52876f229bd35e9df17cd31a06785e18e6f7990c445b584628483d67
# On x86_64 whisper.cpp's GPU code needs newer Vulkan headers than 22.04's, and glslc, which
# 22.04 lacks, compiles its shaders. Both are for the build only. llama.cpp's GPU code pins the
# same Shaderc, glslang, SPIRV-Tools and SPIRV-Headers.
vulkan_headers=1.4.341
vulkan_headers_sha256=8876aad926b2e72bdefddc34885472d5332e2d20aa3ed57313466f0bc982cf3f
shaderc=b64fd42c4a2a9d501c47aca5d3571f7673a5e9cc
shaderc_sha256=b0f73c2f50df5f24e78fae6d04f1e95131c65ea3ea13fd8998a317a5d632a51f
glslang=e1b562a8bed273a02f30b59b66a5d499793cede5
glslang_sha256=907174a24713c6202c146f164bf81783f1fbc79c8cb821a30f18f159eb980312
spirv_tools=ef96ed763b43b59b33b31b362f09a02b729fa1c9
spirv_tools_sha256=82c62146083fd558735a3171cf97cfc47903ca7d368482e87f94bd44883c0f00
spirv_headers=04fd3caa1e8267e4d95c806cad901181728e1006
spirv_headers_sha256=392f4801409aad9c4f1b77745f179952fd6264e4c8bd0fc1bc45dfa6807bf6d0
linuxdeploy=1-alpha-20251107-1
runtime=20251108
case "$(uname -m)" in
    x86_64) arch=x86_64; ubuntu=22.04; qthost=linux; qtarch=linux_gcc_64
        linuxdeploy_sha256=c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
        runtime_sha256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d ;;
    aarch64) arch=arm64; ubuntu=24.04; qthost=linux_arm64; qtarch=linux_gcc_arm64
        linuxdeploy_sha256=620095110d693282b8ebeb244a95b5e911cf8f65f76c88b4b47d16ae6346fcff
        runtime_sha256=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444 ;;
    *) echo "Unsupported architecture" >&2; exit 2 ;;
esac
# shellcheck source=/dev/null
# shellcheck source=/dev/null
. /etc/os-release
[[ "$ID $VERSION_ID" == "ubuntu $ubuntu" ]] || { echo "Build in an ubuntu:$ubuntu container" >&2; exit 2; }
# 24.04 renamed some libraries for 64-bit time.
t64=; [[ $ubuntu == 22.04 ]] || t64=t64
# 22.04's GCC 11 spends minutes on one large file of smoke checks, GCC 12 doesn't, and it
# uses the libstdc++ every 22.04 system already has.
compiler=() player_compiler=()
if [[ $ubuntu == 22.04 ]]; then
    compiler=(g++-12)
    player_compiler=(-DCMAKE_C_COMPILER=gcc-12 -DCMAKE_CXX_COMPILER=g++-12)
fi

export DEBIAN_FRONTEND=noninteractive
bash "$here/update/apt-update.sh"
# Build tools, the libraries FFmpeg and mpv link, the XCB libraries Qt's binaries
# expect, then the test tools. FFmpeg links what Ubuntu's own FFmpeg does. libplacebo's
# Vulkan stubs need Vulkan's headers even without Vulkan.
dependencies=(
    build-essential ca-certificates ccache cmake curl file nasm ninja-build patchelf pkg-config python3-venv squashfs-tools
    hwdata libexpat1-dev libffi-dev libbrotli-dev
    libbz2-dev liblzma-dev libmp3lame-dev libssl-dev libx264-dev zlib1g-dev libvulkan-dev
    libaom-dev libbluray-dev libbs2b-dev libcaca-dev libcdio-paranoia-dev libcodec2-dev libdc1394-dev
    libfontconfig-dev libfreetype-dev libfribidi-dev libgme-dev libgsm1-dev libharfbuzz-dev libavc1394-dev libiec61883-dev
    libjack-jackd2-dev liblilv-dev libmysofa-dev libopenal-dev libopenjp2-7-dev libopenmpt-dev libopus-dev
    librabbitmq-dev librsvg2-dev librubberband-dev libshine-dev libsnappy-dev libsoxr-dev libspeex-dev
    libsrt-openssl-dev libssh-dev libsvtav1enc-dev libtheora-dev libtwolame-dev libvdpau-dev libvidstab-dev
    libvorbis-dev libvpx-dev libwebp-dev libx265-dev libxml2-dev libxvidcore-dev libzimg-dev libzmq3-dev
    libzvbi-dev flite1-dev frei0r-plugins-dev ladspa-sdk ocl-icd-opencl-dev opencl-headers
    libxcb1-dev libxcb-shape0-dev libxcb-shm0-dev libxcb-xfixes0-dev libxv-dev
    libass-dev libasound2-dev libpulse-dev libdrm-dev libegl-dev libgbm-dev
    libgl-dev liblcms2-dev libuchardet-dev libx11-dev libx11-xcb-dev libxcb-dri3-dev libxext-dev libxfixes-dev libxkbcommon-dev
    libxpresent-dev libxrandr-dev libxss-dev libwayland-client0 libwayland-cursor0 libwayland-egl1
    libsecret-tools "libssl3$t64" libdbus-1-3 libfontconfig1 "libglib2.0-0$t64" libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1
    libxcb-randr0 libxcb-render-util0 libxcb-shape0 libxcb-xinerama0 libxcb-xkb1 libxkbcommon-x11-0
    dbus fonts-dejavu-core fonts-noto-cjk libgl1-mesa-dri xauth xvfb "${compiler[@]}"
)
# A signed index can list packages that security.ubuntu.com still returns 404 for.
# Retry downloads only, keeping the security pocket and Ubuntu's signing keys intact.
sources=/etc/apt/sources.list.d/ubuntu.sources
[[ -f $sources ]] || sources=/etc/apt/sources.list
if [[ -f /.dockerenv && -f $sources ]] && grep -Fq '://security.ubuntu.com/' "$sources" &&
   ! apt-get install -y --no-install-recommends --download-only "${dependencies[@]}"; then
    echo "::warning::AppImage dependency download failed. Retrying with Ubuntu's Azure mirror."
    sed -i 's|://security\.ubuntu\.com/|://azure.archive.ubuntu.com/|g' "$sources"
    apt-get update --error-on=any
fi
apt-get install -y --no-install-recommends "${dependencies[@]}"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
download() {
    # Plain --retry skips connection resets during the TLS handshake.
    curl --fail --silent --show-error --location --proto =https --retry 3 --retry-all-errors -o "$work/$1" "$2"
    echo "$3  $work/$1" | sha256sum --check
}
fetch() {
    download "$@"
    tar -xf "$work/$1" -C "$work"
}
github=https://github.com
freedesktop=https://gitlab.freedesktop.org
fetch mpv.tar.gz "$github/mpv-player/mpv/archive/refs/tags/v$mpv.tar.gz" $mpv_sha256
fetch ffmpeg.tar.xz "https://ffmpeg.org/releases/ffmpeg-$ffmpeg.tar.xz" $ffmpeg_sha256
fetch dav1d.tar.xz "https://downloads.videolan.org/pub/videolan/dav1d/$dav1d/dav1d-$dav1d.tar.xz" $dav1d_sha256
fetch libplacebo.tar.gz "$github/haasn/libplacebo/archive/refs/tags/v$libplacebo.tar.gz" $libplacebo_sha256
fetch libdisplay-info.tar.xz "$freedesktop/emersion/libdisplay-info/-/releases/$libdisplay_info/downloads/libdisplay-info-$libdisplay_info.tar.xz" $libdisplay_info_sha256
fetch chromaprint.tar.gz "$github/acoustid/chromaprint/releases/download/v$chromaprint/chromaprint-$chromaprint.tar.gz" $chromaprint_sha256
fetch librist.tar.gz "https://code.videolan.org/rist/librist/-/archive/v$librist/librist-v$librist.tar.gz" $librist_sha256
fetch libjxl.tar.gz "$github/libjxl/libjxl/archive/refs/tags/v$libjxl.tar.gz" $libjxl_sha256
fetch highway.tar.gz "$github/google/highway/releases/download/$highway/highway-$highway.tar.gz" $highway_sha256
fetch libvpl.tar.gz "$github/intel/libvpl/archive/refs/tags/v$libvpl.tar.gz" $libvpl_sha256
fetch wayland.tar.xz "$freedesktop/wayland/wayland/-/releases/$wayland/downloads/wayland-$wayland.tar.xz" $wayland_sha256
fetch wayland-protocols.tar.xz "$freedesktop/wayland/wayland-protocols/-/releases/$wayland_protocols/downloads/wayland-protocols-$wayland_protocols.tar.xz" $wayland_protocols_sha256
fetch nv-codec-headers.tar.gz "$github/FFmpeg/nv-codec-headers/releases/download/n$nv_codec_headers/nv-codec-headers-$nv_codec_headers.tar.gz" $nv_codec_headers_sha256
fetch libva.tar.bz2 "$github/intel/libva/releases/download/$libva/libva-$libva.tar.bz2" $libva_sha256
if [[ $arch == x86_64 ]]; then
    fetch vulkan-headers.tar.gz "$github/KhronosGroup/Vulkan-Headers/archive/refs/tags/v$vulkan_headers.tar.gz" $vulkan_headers_sha256
    fetch shaderc.tar.gz "https://codeload.github.com/google/shaderc/tar.gz/$shaderc" $shaderc_sha256
    fetch glslang.tar.gz "https://codeload.github.com/KhronosGroup/glslang/tar.gz/$glslang" $glslang_sha256
    fetch spirv-tools.tar.gz "https://codeload.github.com/KhronosGroup/SPIRV-Tools/tar.gz/$spirv_tools" $spirv_tools_sha256
    fetch spirv-headers.tar.gz "https://codeload.github.com/KhronosGroup/SPIRV-Headers/tar.gz/$spirv_headers" $spirv_headers_sha256
fi
download linuxdeploy "$github/linuxdeploy/linuxdeploy/releases/download/$linuxdeploy/linuxdeploy-$(uname -m).AppImage" "$linuxdeploy_sha256"
download runtime "$github/AppImage/type2-runtime/releases/download/$runtime/runtime-$(uname -m)" "$runtime_sha256"
chmod +x "$work/linuxdeploy"

# aqt fetches Qt. 22.04's Meson is older than mpv and libplacebo need, and libplacebo
# generates its OpenGL loader with glad and Jinja.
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
# A caller can keep the libraries built below between runs in APPIMAGE_DEPS, a folder
# at the same path every time. It must empty the folder whenever this script or
# appimage-requirements.txt changes.
deps=${APPIMAGE_DEPS:-$work}/deps
headers=${APPIMAGE_DEPS:-$work}/headers
built=${APPIMAGE_DEPS:-$work}/complete
export PATH="$deps/bin:$headers/bin:$work/venv/bin:$PATH"
export PKG_CONFIG_PATH="$deps/lib/pkgconfig:$headers/lib/pkgconfig:$headers/share/pkgconfig" LD_LIBRARY_PATH="$deps/lib:$qtdir/lib"
jobs=$(nproc)
build() { # name source meson options...
    meson setup "$work/build-$1" "$2" --buildtype release --libdir lib "${@:3}"
    meson install -C "$work/build-$1"
}
build_cmake() { # name source cmake options...
    cmake -S "$2" -B "$work/build-$1" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=$deps" \
        -DCMAKE_INSTALL_LIBDIR=lib "-DCMAKE_PREFIX_PATH=$deps" "${@:3}"
    cmake --build "$work/build-$1" --target install
}

multiarch=$(dpkg-architecture -qDEB_HOST_MULTIARCH)
if [[ ! -e $built ]]; then
    # A partial build left by an interrupted run starts over.
    rm -rf "$deps" "$headers"
    # mpv links libwayland-client by its soname and finds 22.04's 1.20 at run time. The
    # AppImage checks confirm it calls nothing newer.
    build wayland "$work/wayland-$wayland" --prefix "$headers" \
        -Ddocumentation=false -Ddtd_validation=false -Dtests=false
    build wayland-protocols "$work/wayland-protocols-$wayland_protocols" --prefix "$headers" -Dtests=false
    make -C "$work/nv-codec-headers-$nv_codec_headers" install PREFIX="$headers"
    if [[ $arch == x86_64 ]]; then
        build_cmake vulkan-headers "$work/Vulkan-Headers-$vulkan_headers" "-DCMAKE_INSTALL_PREFIX=$headers"
        build_cmake spirv-headers "$work/SPIRV-Headers-$spirv_headers" "-DCMAKE_INSTALL_PREFIX=$headers" -DSPIRV_HEADERS_ENABLE_TESTS=OFF
        shaderc_source=$work/shaderc-$shaderc
        cp -R "$work/glslang-$glslang" "$shaderc_source/third_party/glslang"
        cp -R "$work/SPIRV-Tools-$spirv_tools" "$shaderc_source/third_party/spirv-tools"
        cp -R "$work/SPIRV-Headers-$spirv_headers" "$shaderc_source/third_party/spirv-headers"
        # Only glslc is needed. glslang would install targets that need SPIRV-Tools, which shaderc doesn't install.
        cmake -S "$shaderc_source" -B "$work/build-shaderc" -G Ninja -DCMAKE_BUILD_TYPE=Release \
            -DSHADERC_SKIP_TESTS=ON -DSHADERC_SKIP_EXAMPLES=ON -DSHADERC_SKIP_INSTALL=ON -DSHADERC_SKIP_COPYRIGHT_CHECK=ON \
            -DSHADERC_ENABLE_WERROR_COMPILE=OFF -DSPIRV_SKIP_TESTS=ON -DSPIRV_SKIP_EXECUTABLES=ON -DENABLE_GLSLANG_BINARIES=OFF \
            -DSHADERC_ENABLE_HLSL=OFF -DCMAKE_SKIP_INSTALL_RULES=ON
        cmake --build "$work/build-shaderc" --target glslc_exe
        install -D "$work/build-shaderc/glslc/glslc" "$headers/bin/glslc"
    fi
    build libdisplay-info "$work/libdisplay-info-$libdisplay_info" --prefix "$deps"
    # libva loads video drivers no newer than itself, and they come from the user's distribution.
    # Look where Debian, Fedora, openSUSE and Arch keep them.
    build libva "$work/libva-$libva" --prefix "$deps" \
        -Dwith_glx=no -Dwith_x11=yes -Dwith_wayland=yes "-Ddriverdir=/usr/lib/$multiarch/dri:/usr/lib64/dri:/usr/lib64/dri-nonfree:/usr/lib64/dri-freeworld:/usr/lib/dri"
    build dav1d "$work/dav1d-$dav1d" --prefix "$deps" -Denable_tools=false -Denable_tests=false
    build librist "$work/librist-v$librist" --prefix "$deps" -Duse_mbedtls=false -Dbuilt_tools=false -Dtest=false
    # libjxl links Highway into itself.
    build_cmake highway "$work/highway-$highway" -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DBUILD_TESTING=OFF -DHWY_ENABLE_TESTS=OFF -DHWY_ENABLE_EXAMPLES=OFF -DHWY_ENABLE_CONTRIB=OFF
    build_cmake libjxl "$work/libjxl-$libjxl" -DBUILD_TESTING=OFF -DJPEGXL_FORCE_SYSTEM_BROTLI=ON -DJPEGXL_FORCE_SYSTEM_HWY=ON \
        -DJPEGXL_ENABLE_SKCMS=OFF -DJPEGXL_ENABLE_TOOLS=OFF -DJPEGXL_ENABLE_DOXYGEN=OFF -DJPEGXL_ENABLE_MANPAGES=OFF \
        -DJPEGXL_ENABLE_BENCHMARK=OFF -DJPEGXL_ENABLE_EXAMPLES=OFF -DJPEGXL_ENABLE_JNI=OFF -DJPEGXL_ENABLE_SJPEG=OFF \
        -DJPEGXL_ENABLE_OPENEXR=OFF
    # Quick Sync exists only on Intel's processors, as in Ubuntu.
    qsv=()
    if [[ $arch == x86_64 ]]; then
        build_cmake libvpl "$work/libvpl-$libvpl" -DBUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF
        qsv=(--enable-libvpl)
    fi
    # FFmpeg links chromaprint, so chromaprint uses its own FFT.
    build_cmake chromaprint "$work/chromaprint-$chromaprint" -DFFT_LIB=kissfft -DBUILD_SHARED_LIBS=ON \
        -DBUILD_TOOLS=OFF -DBUILD_TESTS=OFF
    # The libraries, filters, devices and hardware decoders and encoders of Ubuntu's FFmpeg,
    # except Vulkan and those needing newer libraries than 22.04 has or Rust. OpenSSL stands
    # in for GnuTLS because Qt uses it too. Player is GPLv3, so version 3 applies.
    (cd "$work/ffmpeg-$ffmpeg" && ./configure --prefix="$deps" --libdir="$deps/lib" \
        --enable-shared --disable-static --disable-doc --disable-debug --disable-ffplay \
        --enable-gpl --enable-version3 --disable-autodetect \
        --enable-bzlib --enable-iconv --enable-lzma --enable-zlib --enable-openssl --enable-libxml2 \
        --enable-chromaprint --enable-frei0r --enable-ladspa --enable-lv2 --enable-opencl \
        --enable-libaom --enable-libass --enable-libbluray --enable-libbs2b --enable-libcaca --enable-libcdio \
        --enable-libcodec2 --enable-libdav1d --enable-libflite --enable-libfontconfig --enable-libfreetype \
        --enable-libfribidi --enable-libgme --enable-libgsm --enable-libharfbuzz --enable-libjxl --enable-libmp3lame \
        --enable-libmysofa --enable-libopenjpeg --enable-libopenmpt --enable-libopus --enable-librabbitmq \
        --enable-librist --enable-librsvg --enable-librubberband --enable-libshine --enable-libsnappy --enable-libsoxr \
        --enable-libspeex --enable-libsrt --enable-libssh --enable-libsvtav1 --enable-libtheora --enable-libtwolame \
        --enable-libvidstab --enable-libvorbis --enable-libvpx --enable-libwebp --enable-libx264 --enable-libx265 \
        --enable-libxvid --enable-libzimg --enable-libzmq --enable-libzvbi \
        --enable-alsa --enable-libpulse --enable-libjack --enable-openal --enable-libdc1394 --enable-libiec61883 \
        --enable-xlib --enable-libxcb --enable-libxcb-shm --enable-libxcb-xfixes --enable-libxcb-shape \
        --enable-libdrm --enable-vaapi --enable-vdpau --enable-ffnvcodec --enable-cuda --enable-cuvid --enable-nvdec \
        --enable-nvenc "${qsv[@]}" &&
        make -j"$jobs" && make install)
    build libplacebo "$work/libplacebo-$libplacebo" --prefix "$deps" \
        -Dopengl=enabled -Dlcms=enabled -Dvulkan=disabled -Dd3d11=disabled -Dglslang=disabled -Dshaderc=disabled \
        -Dlibdovi=disabled -Dunwind=disabled -Dxxhash=disabled -Ddemos=false -Dtests=false
    # Ubuntu's mpv is older than the 0.38 Player needs. PulseAudio output also reaches
    # PipeWire, whose own client library needs plugins from the same build.
    build mpv "$work/mpv-$mpv" --prefix "$deps" \
        -Dlibmpv=true -Dcplayer=false -Dbuild-date=false -Dauto_features=disabled \
        -Dalsa=enabled -Dpulse=enabled -Diconv=enabled -Dlcms2=enabled -Duchardet=enabled -Dzlib=enabled \
        -Dgl=enabled -Dplain-gl=enabled -Degl=enabled -Dx11=enabled -Degl-x11=enabled -Dwayland=enabled -Degl-wayland=enabled \
        -Ddrm=enabled -Dgbm=enabled -Dvaapi=enabled -Dvaapi-drm=enabled -Dvaapi-x11=enabled -Dvaapi-wayland=enabled \
        -Dcuda-hwaccel=enabled -Dcuda-interop=enabled
    touch "$built"
fi

build=$work/build
# A caller can keep Player's compiled objects between runs in APPIMAGE_CCACHE, a ccache
# folder. Paths inside this run's temporary folder count as relative, so they match.
launcher=()
if [[ -n ${APPIMAGE_CCACHE:-} ]]; then
    export CCACHE_DIR=$APPIMAGE_CCACHE CCACHE_BASEDIR=$work CCACHE_COMPILERCHECK=content CCACHE_MAXSIZE=500M
    launcher=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
    ccache --zero-stats
fi
cmake -S "$here" -B "$build" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON "-DCMAKE_PREFIX_PATH=$qtdir;$deps;$headers" \
    "${player_compiler[@]}" "${launcher[@]}" "$@"
cmake --build "$build" --parallel "$jobs"
if [[ -n ${APPIMAGE_CCACHE:-} ]]; then ccache --show-stats; fi
ctest --test-dir "$build" --output-on-failure --parallel "$jobs"

app=$work/AppDir
mkdir -p "$app/usr/bin" "$app/usr/plugins" "$app/usr/qml" "$app/usr/share/player"
cp "$build/player" "$build/player-whisper" "$build/player-translate" "$deps/bin/ffmpeg" "$deps/bin/ffprobe" "$(command -v secret-tool)" "$app/usr/bin/"
# On x86-64 each engine brings its ggml libraries and one CPU variant per instruction level.
engine_cpu=()
if [[ -d $build/whisper-cpu ]]; then
    engines=$app/usr/lib/player/engines
    mkdir -p "$engines"
    cp "$build"/lib{whisper,whisper-ggml,whisper-ggml-base,llama,translate-ggml,translate-ggml-base}.so "$engines/"
    cp -R "$build/whisper-cpu" "$build/translate-cpu" "$engines/"
    engine_cpu=(--deploy-deps-only "$engines" --deploy-deps-only "$engines/whisper-cpu"
                --deploy-deps-only "$engines/translate-cpu")
    # The GPU code needs only the engines' libraries and the system's Vulkan loader.
    if [[ -d $build/whisper-gpu ]]; then
        cp -R "$build/whisper-gpu" "$build/translate-gpu" "$engines/"
    fi
fi
# The build generates the launcher, which names a build made from source Player Dev.
entry=("$build"/launcher/*.desktop)
[[ ${#entry[@]} == 1 ]]
id=$(basename "${entry[0]}" .desktop)
cp "${entry[0]}" "$app/"
cp "$build/player.png" "$app/$id.png"
# Player copies these into the user's app menu.
cp "${entry[0]}" "$build/player.png" "$here/linux/player_emblem.py" "$app/usr/share/player/"
cp /usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc "$app/usr/share/player/"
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
APPIMAGE_EXTRACT_AND_RUN=1 "$work/linuxdeploy" --appdir "$app" --deploy-deps-only "$app/usr/bin" "${arguments[@]}" "${engine_cpu[@]}" \
    --library "$lib/libssl.so.3" --library "$lib/libcrypto.so.3" \
    --library "$lib/libjack.so.0" --library "$lib/libusb-1.0.so.0" --exclude-library 'libvulkan.so*'
# The GPU code uses the system's Vulkan loader, which matches its graphics drivers.
if find "$app" -name 'libvulkan.so*' | grep .; then echo "The AppImage must not bring a Vulkan loader" >&2; exit 1; fi
# Each helper must still find its engine and load a CPU variant after linuxdeploy moved things.
"$app/usr/bin/player-whisper" --version | grep "(CPU: .*OPENMP"
"$app/usr/bin/player-translate" --version | grep "(CPU: .*OPENMP"
doc=$app/usr/share/doc
mkdir -p "$doc"/{player,mpv,ffmpeg,dav1d,libplacebo,libdisplay-info,chromaprint,librist,libjxl,highway,libva}
cp "$here/../../LICENSE" "$build/whisper-LICENSE.txt" "$build/translate-LICENSE.txt" "$build/language-LICENSE.txt" "$doc/player/"
cp /usr/share/doc/fonts-noto-cjk/copyright "$doc/player/NotoSansCJK-LICENSE.txt"
cp "$work/mpv-$mpv"/{Copyright,LICENSE.GPL,LICENSE.LGPL} "$doc/mpv/"
cp "$work/ffmpeg-$ffmpeg"/{LICENSE.md,COPYING.GPLv3} "$doc/ffmpeg/"
cp "$work/dav1d-$dav1d/COPYING" "$doc/dav1d/"
cp "$work/libplacebo-$libplacebo/LICENSE" "$doc/libplacebo/"
cp "$work/libdisplay-info-$libdisplay_info/LICENSE" "$doc/libdisplay-info/"
cp "$work/chromaprint-$chromaprint/LICENSE.md" "$doc/chromaprint/"
# Chromaprint compiles KissFFT in, under its own license.
cp "$work/chromaprint-$chromaprint/src/3rdparty/kissfft/COPYING" "$doc/chromaprint/KISSFFT-COPYING"
cp "$work/chromaprint-$chromaprint/src/3rdparty/kissfft/LICENSES/BSD-3-Clause" "$doc/chromaprint/KISSFFT-BSD-3-Clause"
cp "$work/librist-v$librist/COPYING" "$doc/librist/"
cp "$work/libjxl-$libjxl/LICENSE" "$doc/libjxl/"
cp "$work/highway-$highway/LICENSE" "$doc/highway/"
if [[ $arch == x86_64 ]]; then mkdir "$doc/libvpl" && cp "$work/libvpl-$libvpl/LICENSE" "$doc/libvpl/"; fi
cp "$work/libva-$libva/COPYING" "$doc/libva/"

mkdir "$out"
out=$(cd "$out" && pwd)
name=Player-$version-Linux-$arch.AppImage
mksquashfs "$app" "$work/image" -root-owned -noappend -no-progress -comp zstd -Xcompression-level 19 -b 1M
cat "$work/runtime" "$work/image" > "$out/$name"
chmod 755 "$out/$name"
(cd "$out" && sha256sum -b "$name" > "$name.sha256")
ls -lh "$out/$name"
