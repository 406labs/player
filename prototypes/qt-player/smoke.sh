#!/bin/sh
set -eu
binary=${1:?usage: smoke.sh path/to/player-qt [capture.png]}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ffmpeg -nostdin -loglevel error -f lavfi -i 'color=red:size=640x360:rate=24:duration=12' \
  -vf 'drawbox=x=0:y=180:w=640:h=180:color=blue:t=fill' -c:v libx264 -preset ultrafast -pix_fmt yuv420p "$tmp/sample.mkv"
printf '1\n00:00:00,100 --> 00:00:11,000\nPlayer subtitle check\n' > "$tmp/sample.srt"
if [ "$#" -ge 2 ]; then
    "$binary" --headless --capture "$2" "$tmp/sample.mkv"
else
    "$binary" --headless "$tmp/sample.mkv"
fi
