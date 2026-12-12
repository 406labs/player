#!/bin/bash
# Open a video and an audio file in the built Linux app under a virtual X display, once per kind
# of OpenGL the system might offer: desktop OpenGL, OpenGL ES only, and none. Each run must reach
# its expected state and quit cleanly on SIGTERM; a GTK abort fails the check.
# Needs xvfb-run, dbus-run-session and ffmpeg, and Mesa's software driver for OpenGL.
# Usage: scripts/test-linux-graphics.sh [path to Player]   (default: the debug build)
set -euo pipefail
cd "$(dirname "$0")/.."

# A private session bus keeps the app's single-instance registration and media controls
# away from any desktop session, and Xvfb stands in for a display.
if [ -z "${PLAYER_GRAPHICS_BUS:-}" ]; then
    exec dbus-run-session -- env PLAYER_GRAPHICS_BUS=1 "$0" "$@"
fi
if [ -z "${PLAYER_GRAPHICS_DISPLAY:-}" ]; then
    exec env PLAYER_GRAPHICS_DISPLAY=1 xvfb-run -a -s "-screen 0 1280x800x24" "$0" "$@"
fi

player="${1:-$(swift build -c debug --show-bin-path)/Player}"
[ -x "$player" ] || { echo "Player not found at $player; run scripts/build-linux.sh debug first" >&2; exit 1; }

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
ffmpeg -loglevel error -f lavfi -i testsrc2=size=320x240:rate=25 -f lavfi -i sine=frequency=440 \
    -t 3 -c:v libx264 -pix_fmt yuv420p -c:a aac "$work/clip.mp4"
ffmpeg -loglevel error -f lavfi -i sine=frequency=440 -t 3 "$work/tone.mp3"

failures=0

# run_case NAME GDK_DEBUG FILE EXPECTED... — each EXPECTED is a stderr line that must appear,
# or, prefixed with "!", one that must not.
run_case() {
    local name=$1 debug=$2 file=$3
    shift 3
    local home="$work/$name" log="$work/$name.log"
    mkdir -p "$home"
    env HOME="$home" XDG_DATA_HOME="$home/data" XDG_CACHE_HOME="$home/cache" XDG_CONFIG_HOME="$home/config" \
        GDK_BACKEND=x11 GTK_A11Y=none GDK_DEBUG="$debug" LIBGL_ALWAYS_SOFTWARE=1 PLAYER_RENDER_PROBE=1 \
        "$player" "$file" >/dev/null 2>"$log" &
    local pid=$! waited=0 missing
    while :; do
        missing=()
        for line in "$@"; do
            [[ $line == !* ]] && continue
            grep -qF -- "$line" "$log" || missing+=("$line")
        done
        [ ${#missing[@]} -eq 0 ] && break
        kill -0 "$pid" 2>/dev/null || break
        [ "$waited" -ge 30 ] && break
        sleep 0.5; waited=$((waited + 1))
    done
    # Give an error that is reported late a moment to show, then ask the app to quit.
    sleep 1
    local status=0
    if kill -0 "$pid" 2>/dev/null; then
        kill -TERM "$pid"
        wait "$pid" || status=$?
    else
        wait "$pid" || status=$?
        [ "$status" -eq 0 ] && status=-1
    fi

    local problems=()
    [ ${#missing[@]} -gt 0 ] && problems+=("missing: ${missing[*]}")
    for line in "$@"; do
        [[ $line == !* ]] && grep -qF -- "${line#!}" "$log" && problems+=("unexpected: ${line#!}")
    done
    grep -q "Gtk:ERROR" "$log" && problems+=("GTK aborted")
    [ "$status" -eq -1 ] && problems+=("exited before it was asked to quit")
    [ "$status" -gt 0 ] && problems+=("exit status $status")
    if [ ${#problems[@]} -eq 0 ]; then
        echo "ok   $name"
    else
        echo "FAIL $name: ${problems[*]}"
        sed 's/^/     | /' "$log"
        failures=$((failures + 1))
    fi
}

run_case desktop-gl-video "" "$work/clip.mp4" "Player: rendered video"
run_case gles-video gl-disable-gl "$work/clip.mp4" "Player: renderer ready (gles)" "Player: rendered video"
run_case gles-audio gl-disable-gl "$work/tone.mp3" "Player: renderer ready (gles)"
run_case no-gl-video gl-disable "$work/clip.mp4" "Player: video error" "!Player: renderer ready"
run_case no-gl-audio gl-disable "$work/tone.mp3" "Player: video error" "!Player: renderer ready"

[ "$failures" -eq 0 ] || { echo "$failures graphics check(s) failed" >&2; exit 1; }
echo "All graphics checks passed"
