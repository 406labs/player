#!/bin/bash
# Build the app and create the common media for one smoke test or a whole suite.
set -euo pipefail
cd "$(dirname "$0")/.."
fixture_dir="${1:?missing fixture directory}"
./scripts/build-app.sh
cat > "$fixture_dir/subtitles.srt" <<'SRT'
1
00:00:02,000 --> 00:00:05,000
This is a local playback test.

2
00:00:08,000 --> 00:00:12,000
Match this line to the moment you hear it.

3
00:00:15,000 --> 00:00:19,000
Your subtitle timing is remembered.
SRT
ffmpeg -nostdin -v error -f lavfi -i 'testsrc2=size=960x540:rate=24:duration=24' \
    -f lavfi -i 'sine=frequency=440:duration=24' -i "$fixture_dir/subtitles.srt" \
    -map 0:v -map 1:a -map 1:a -map 2:s -map 2:s -c:v libx264 -preset ultrafast -crf 28 -c:a aac -c:s srt \
    -metadata:s:a:0 language=eng -metadata:s:a:1 language=spa \
    -metadata:s:s:0 language=eng -metadata:s:s:1 language=spa -y "$fixture_dir/Playback test.mkv"
