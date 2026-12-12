#!/bin/sh
set -eu
# Private compositor. Needs Weston and access to the guest's render node.
runtime=$(mktemp -d)
export XDG_RUNTIME_DIR="$runtime" WAYLAND_DISPLAY=player-qt-smoke QT_QPA_PLATFORM=wayland
weston --backend=headless --renderer=gl --socket="$WAYLAND_DISPLAY" --idle-time=0 --log="$runtime/weston.log" &
compositor=$!
trap 'kill "$compositor" 2>/dev/null || true; wait "$compositor" 2>/dev/null || true; rm -rf "$runtime"' EXIT
attempt=0
until [ -S "$runtime/$WAYLAND_DISPLAY" ]; do
    if ! kill -0 "$compositor" 2>/dev/null || [ "$attempt" -ge 100 ]; then
        cat "$runtime/weston.log" >&2
        exit 1
    fi
    attempt=$((attempt + 1))
    sleep 0.1
done
"$(dirname "$0")/smoke.sh" "$@"
