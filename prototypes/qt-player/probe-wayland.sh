#!/usr/bin/env bash
# Compare GTK and standalone mpv on a private Wayland compositor and bus.
# Run as the desktop user with access to the guest render node.
set -euo pipefail
if [[ ${1:-} != --headless || $# != 3 ]]; then
    echo "Usage: bash probe-wayland.sh --headless /path/to/GTK-Player /path/to/mpv" >&2
    exit 2
fi
if [[ -z ${PLAYER_PROBE_SESSION:-} ]]; then
    exec dbus-run-session -- env PLAYER_PROBE_SESSION=1 timeout -k 5 180 bash "$0" "$@"
fi
player=$(realpath "$2")
mpv=$(realpath "$3")
work=$(mktemp -d)
export XDG_RUNTIME_DIR="$work" WAYLAND_DISPLAY=player-probe GDK_BACKEND=wayland GTK_A11Y=none
unset DISPLAY
weston --backend=headless --renderer=gl --socket="$WAYLAND_DISPLAY" --idle-time=0 --log="$work/weston.log" &
compositor=$!
cleanup() {
    if [[ -n ${pid:-} ]]; then kill "$pid" 2>/dev/null || true; fi
    kill "$compositor" 2>/dev/null || true
    wait "$compositor" 2>/dev/null || true
    if [[ $1 == 0 ]]; then rm -rf "$work"; else echo "Probe logs retained in $work" >&2; fi
}
trap 'cleanup $?' EXIT
for ((i=0; i<100; i++)); do
    [[ -S $work/$WAYLAND_DISPLAY ]] && break
    sleep .1
done
[[ -S $work/$WAYLAND_DISPLAY ]]
grep 'GL renderer:' "$work/weston.log"
cd "$work"
bus() {
    gdbus call --session --timeout 3 --dest org.mpris.MediaPlayer2.app.player.Player \
        --object-path /org/mpris/MediaPlayer2 --method "$@"
}
property() { bus org.freedesktop.DBus.Properties.Get org.mpris.MediaPlayer2.Player "$1"; }
position() { property Position | sed -nE 's/.*int64 ([0-9]+).*/\1/p'; }
action() { bus "org.mpris.MediaPlayer2.Player.$1" >/dev/null; }
check_playing() {
    local start
    for ((attempt=0; attempt<50; attempt++)); do
        if [[ $(property Metadata 2>/dev/null) == *"xesam:title"*"'$1'"* && $(property PlaybackStatus) == *Playing* ]]; then
            start=$(position)
            sleep .6
            if [[ -n $start && $(position) -gt $start ]]; then echo "Playing $1"; return; fi
        fi
        sleep .1
    done
    echo "No playback progress for $1" >&2
    return 1
}
for mode in native software; do
    echo "Testing $mode"
    export HOME="$work/$mode" XDG_CONFIG_HOME="$work/$mode/config" XDG_DATA_HOME="$work/$mode/data" XDG_CACHE_HOME="$work/$mode/cache"
    mkdir -p "$HOME/media"
    cd "$HOME/media"
    if [[ $mode == software ]]; then export LIBGL_ALWAYS_SOFTWARE=true GSK_RENDERER=cairo; else unset LIBGL_ALWAYS_SOFTWARE GSK_RENDERER; fi
    ffmpeg -nostdin -v error -f lavfi -i testsrc2=s=854x480:r=24:d=30 -c:v libx264 -preset ultrafast -an a.mp4
    cp a.mp4 b.mp4
    timeout -k 3 25 "$mpv" --no-config --no-audio --vo=gpu --gpu-api=opengl --gpu-context=wayland \
        --length=3 a.mp4 b.mp4 > "$HOME/mpv.log" 2>&1
    grep -a 'Playing: b.mp4' "$HOME/mpv.log" >/dev/null
    grep -a 'Exiting... (End of file)' "$HOME/mpv.log" >/dev/null
    echo "mpv playlist finished"
    PLAYER_RENDER_PROBE=1 "$player" "$PWD/a.mp4" > "$HOME/gtk.log" 2>&1 &
    pid=$!
    check_playing a
    grep 'Player: rendered video' "$HOME/gtk.log"
    action Pause
    sleep .5
    [[ $(property PlaybackStatus) == *Paused* ]]
    action Play
    check_playing a
    for ((pass=0; pass<3; pass++)); do
        action Next
        check_playing b
        action Previous
        check_playing a
    done
    kill -TERM "$pid"
    wait "$pid"
    pid=
    echo "GTK shutdown passed"
done
