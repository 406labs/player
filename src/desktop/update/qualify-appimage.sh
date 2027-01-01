#!/usr/bin/env bash
# Check the packaged AppImage on this distribution. Never uses an installed mpv, FFmpeg or Qt.
# Needs Xvfb, Weston, Mesa, D-Bus, gnome-keyring, python3-gi and DejaVu Sans, plus
# the libraries any desktop has.
set -euo pipefail
# Player runs as an ordinary user, and Fedora's keyring refuses to start as a container's root.
if [[ $EUID == 0 ]]; then exec setpriv --reuid 65534 --regid 65534 --clear-groups bash "$0" "$@"; fi
here=$(cd "$(dirname "$0")/.." && pwd)
image=$(realpath "${1:?usage: qualify-appimage.sh path/to/Player.AppImage}")
version=$(tr -d '[:space:]' < "$here/VERSION.txt")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export HOME="$work/home" XDG_RUNTIME_DIR="$work/runtime" LC_ALL=C.UTF-8
unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME
mkdir -m 700 "$HOME" "$XDG_RUNTIME_DIR"
# Containers have no FUSE. A desktop mounts the image instead of unpacking it.
[[ -e /dev/fuse ]] || export APPIMAGE_EXTRACT_AND_RUN=1

(cd "$(dirname "$image")" && sha256sum --check "$(basename "$image").sha256")
# Version checks run before any display exists.
check_version() {
    local reported
    reported=$(QT_QPA_PLATFORM=offscreen "$@" --headless --version) # Stops here if it fails after printing.
    [[ $reported == "PlayerQt $version" ]]
}
check_version "$image"
# The way to start it without FUSE, from the README.
check_version env -u APPIMAGE_EXTRACT_AND_RUN "$image" --appimage-extract-and-run
(cd "$work" && "$image" --appimage-extract >/dev/null)
tools=$work/squashfs-root/usr/bin
"$tools/player-whisper" --version | grep "(CPU: .*OPENMP"
"$tools/player-translate" --version | grep "(CPU: .*OPENMP"
# Not every system has OpenMP's library.
test -s "$work/squashfs-root/usr/lib/libgomp.so.1"
test -s "$work/squashfs-root/usr/share/doc/player/translate-LICENSE.txt"
test -s "$work/squashfs-root/usr/share/doc/player/language-LICENSE.txt"
test -s "$work/squashfs-root/usr/share/doc/player/whisper-LICENSE.txt"
test -s "$work/squashfs-root/usr/share/doc/player/NotoSansCJK-LICENSE.txt"
test -s "$work/squashfs-root/usr/share/player/NotoSansCJK-Regular.ttc"
# The system's libwayland-client and libstdc++ stand in for bundled copies, so check every
# function the AppImage calls, not just every library.
missing=$(find "$work/squashfs-root" -type f \( -name '*.so*' -o -perm -u+x \) -not -path '*/engines/*-gpu/*' \
    -exec ldd -r {} + 2>/dev/null | grep -E 'not found|undefined symbol' | sort -u || true)
# The GPU code uses the system's Vulkan loader, which comes with the graphics drivers. Where it's
# missing, the GPU code doesn't load and the processor does the work, so only Vulkan may be missing.
missing+=$(find "$work/squashfs-root" -type f -path '*/engines/*-gpu/*' -exec ldd -r {} + 2>/dev/null |
    grep -E 'not found|undefined symbol' |
    grep -vE '^[[:space:]]*libvulkan\.so\.1 => not found|^undefined symbol: vk[A-Za-z0-9_]+[[:space:]]' | sort -u || true)
[[ -z $missing ]] || { echo "Libraries or functions missing on this system:" >&2; echo "$missing" >&2; exit 1; }
# Nor may the image bring its own loader, which wouldn't know this system's drivers.
if find "$work/squashfs-root" -name 'libvulkan.so*' | grep .; then echo "The AppImage brings a Vulkan loader" >&2; exit 1; fi
loaders=$(find "$work/squashfs-root" -type f -path '*/engines/*-gpu/*' -exec ldd {} + 2>/dev/null | grep -F 'libvulkan.so.1 =>' | sort -u || true)
echo "Vulkan loader: ${loaders:-none}"
if grep -F "$work/squashfs-root" <<<"$loaders"; then exit 1; fi

# The smoke test counts bright subtitle pixels, and thinner default fonts fall short.
mkdir "$work/fonts"
find /usr/share/fonts -name 'DejaVuSans*.ttf' -exec cp {} "$work/fonts/" \;
cat > "$work/fonts.conf" <<CONF
<?xml version="1.0"?><!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig><dir>$work/fonts</dir><cachedir>$work/fonts/cache</cachedir></fontconfig>
CONF
# It encodes its own media, with the packaged FFmpeg.
FONTCONFIG_FILE="$work/fonts.conf" PATH="$tools:$PATH" xvfb-run -a bash "$here/smoke.sh" "$image"

"$tools/ffmpeg" -nostdin -loglevel error -f lavfi -i testsrc2=size=640x360:rate=24:duration=60 \
    -c:v libx264 -preset ultrafast "$work/video.mkv"
desktop=(dbus-run-session -- python3 -B "$here/linux/test_desktop.py" "$image" "$tools/secret-tool" "$work/video.mkv")
echo "Testing X11"
xvfb-run -a "${desktop[@]}"
echo "Testing Wayland"
# Weston 11 and older (Ubuntu 22.04 has 9) name backends by module and have no --renderer.
headless=(--backend=headless --renderer=pixman)
if [[ $(weston --version) =~ ([0-9]+)\. ]] && ((BASH_REMATCH[1] < 12)); then
    headless=(--backend=headless-backend.so --use-pixman)
fi
weston "${headless[@]}" --socket=player-appimage --idle-time=0 --log="$work/weston.log" &
compositor=$!
trap 'kill "$compositor" 2>/dev/null || true; rm -rf "$work"' EXIT
for ((i = 0; i < 100; i++)); do [[ -S $XDG_RUNTIME_DIR/player-appimage ]] && break; sleep 0.1; done
env -u DISPLAY WAYLAND_DISPLAY=player-appimage QT_QPA_PLATFORM=wayland "${desktop[@]}"

# The in-app updater's replacement script.
live=$work/Player.AppImage
next=$work/next.AppImage
digest=$(sha256sum "$image" | cut -c1-64)
install() { QT_QPA_PLATFORM=offscreen /bin/sh -c "$(cat "$here/update/install-appimage.sh")" player-update "$live" "$next" "$1" 0.0.1 "$2" "$(uname -m)" "$(stat -c %s:%Y "$live")"; }
echo previous > "$live"
cp "$image" "$next"
for arguments in "$(printf '0%.0s' {1..64}) $version" "$digest 999.0.0"; do
    # shellcheck disable=SC2086
    if install $arguments; then echo "Updater accepted $arguments" >&2; exit 1; fi
    [[ $(cat "$live") == previous && -f $next ]]
done
install "$digest" "$version"
[[ ! -e $next ]]
check_version "$live"
echo "Passed on $(. /etc/os-release && echo "$PRETTY_NAME")"
