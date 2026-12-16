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
[[ $(QT_QPA_PLATFORM=offscreen "$image" --headless --version) == "PlayerQt $version" ]]
# The way to start it without FUSE, from the README.
[[ $(env -u APPIMAGE_EXTRACT_AND_RUN QT_QPA_PLATFORM=offscreen "$image" --appimage-extract-and-run --headless --version) == "PlayerQt $version" ]]
(cd "$work" && "$image" --appimage-extract >/dev/null)
tools=$work/squashfs-root/usr/bin
missing=$(find "$work/squashfs-root" -type f \( -name '*.so*' -o -perm -u+x \) -exec ldd {} + 2>/dev/null | grep 'not found' | sort -u || true)
[[ -z $missing ]] || { echo "Libraries missing on this system:" >&2; echo "$missing" >&2; exit 1; }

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
weston --backend=headless --renderer=pixman --socket=player-appimage --idle-time=0 --log="$work/weston.log" &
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
[[ ! -e $next && $(QT_QPA_PLATFORM=offscreen "$live" --headless --version) == "PlayerQt $version" ]]
echo "Passed on $(. /etc/os-release && echo "$PRETTY_NAME")"
