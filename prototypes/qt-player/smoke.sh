#!/bin/sh
set -eu
binary=${1:?usage: smoke.sh path/to/player-qt [capture.png]}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/chapters.txt" <<'CHAPTERS'
;FFMETADATA1
[CHAPTER]
TIMEBASE=1/1000
START=0
END=4000
title=Opening
[CHAPTER]
TIMEBASE=1/1000
START=4000
END=8000
title=Middle
[CHAPTER]
TIMEBASE=1/1000
START=8000
END=12000
title=End
CHAPTERS
# Encode the frame number modulo 32 as five red/green blocks above the timeline.
filter='drawbox=x=0:y=180:w=640:h=180:color=blue:t=fill'
for bit in 0 1 2 3 4; do
  filter="$filter,drawbox=x=$((352 + 48 * bit)):y=60:w=48:h=60:color=lime:t=fill:enable='bitand(n,$((1 << bit)))'"
done
ffmpeg -nostdin -loglevel error -f lavfi -i 'color=red:size=640x360:rate=24:duration=12' \
  -f lavfi -i 'anullsrc=r=48000:cl=stereo:d=12' -f ffmetadata -i "$tmp/chapters.txt" \
  -map_chapters 2 -map 0:v -map 1:a -map 1:a \
  -metadata:s:a:0 title=Original -metadata:s:a:1 title=Commentary -c:a aac \
  -vf "$filter" -c:v libx264 -preset ultrafast -pix_fmt yuv420p "$tmp/Episode 2.mkv"
printf '1\n00:00:00,100 --> 00:00:11,000\nPlayer subtitle check\n' > "$tmp/Episode 2.srt"
cp "$tmp/Episode 2.mkv" "$tmp/Episode 10.mkv"
mkdir "$tmp/Season 2"
cp "$tmp/Episode 2.mkv" "$tmp/Season 2/Episode 1.mkv"
cat > "$tmp/intro.txt" <<'INTRO'
;FFMETADATA1
[CHAPTER]
TIMEBASE=1/1000
START=0
END=10000
title=Intro
[CHAPTER]
TIMEBASE=1/1000
START=10000
END=12000
title=Main
INTRO
ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -f ffmetadata -i "$tmp/intro.txt" \
  -map 0 -map_chapters 1 -c copy "$tmp/Season 2/Intro.mkv"
ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -vn -c:a copy "$tmp/Season 2/Audio only.m4a"
if [ -n "${PLAYER_QT_SOAK_SECONDS:-}" ]; then
    "$binary" --headless --soak "$PLAYER_QT_SOAK_SECONDS" "$tmp/Episode 2.mkv"
elif [ "$#" -ge 2 ]; then
    "$binary" --headless --capture "$2" "$tmp/Episode 2.mkv"
else
    "$binary" --headless "$tmp/Episode 2.mkv"
fi
