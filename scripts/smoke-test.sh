#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
fixture_dir="$(mktemp -d /tmp/player-smoke.XXXXXX)"
trap 'rm -rf "$fixture_dir"' EXIT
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
media_file="$fixture_dir/Playback test.mkv"
for argument in "$@"; do
    if [ "$argument" = "--history-test" ]; then
        cp "$media_file" "$fixture_dir/Another episode.mkv"
        export PLAYER_HISTORY_FILE="$fixture_dir/History.json"
    fi
    if [ "$argument" = "--folder-test" ]; then
        mv "$media_file" "$fixture_dir/Episode 2.mkv"
        media_file="$fixture_dir/Episode 2.mkv"
        cp "$media_file" "$fixture_dir/Episode 1.mkv"
        cp "$media_file" "$fixture_dir/Episode 10.mkv"
        cp "$media_file" "$fixture_dir/.hidden.mkv"
        mkdir "$fixture_dir/Subfolder.mkv"
    fi
done
./scripts/build-app.sh
PLAYER_SMOKE_OUTPUT="$fixture_dir/result.json" python3 - "$media_file" "$@" <<'PY'
import os, subprocess, sys
visible = "--interaction-test" in sys.argv or "--visible" in sys.argv or any(
    key.startswith("PLAYER_") and "SCREENSHOT" in key for key in os.environ)
mode = [] if visible else ["--headless"]
args = [arg for arg in sys.argv[1:] if arg != "--visible"]
subprocess.run(["dist/Player.app/Contents/MacOS/Player", "--smoke-test", *mode, *args], check=True, timeout=30)
if "--history-test" in sys.argv:
    subprocess.run(["dist/Player.app/Contents/MacOS/Player", "--smoke-test", *mode, "--history-relaunch-test"], check=True, timeout=30)
PY
python3 - "$fixture_dir/result.json" "$media_file" <<'PY'
import json, subprocess, sys
with open(sys.argv[1]) as f:
    result = json.load(f)
print(json.dumps(result, indent=2))
if "seekChecks" in result:
    assert result["seekChecks"] and all(result["seekChecks"].values()), result
    sys.exit(0)
if "transcriptChecks" in result:
    assert result["transcriptChecks"] and all(result["transcriptChecks"].values()), result
    sys.exit(0)
if "historyChecks" in result:
    assert result["historyChecks"] and all(result["historyChecks"].values()), result
    sys.exit(0)
if "syncChecks" in result:
    assert result["syncChecks"] and all(result["syncChecks"].values()), result
    sys.exit(0)
if "folderChecks" in result:
    assert result["folderChecks"] and all(result["folderChecks"].values()), result
    sys.exit(0)
if "interactionChecks" in result:
    assert result["interactionChecks"] and all(result["interactionChecks"].values()), result
    # The interaction test exits using Cmd+W after seeking while paused.
    saved = json.loads(subprocess.check_output(["/usr/bin/xattr", "-p", "com.carlos.player.playback", sys.argv[2]]))
    assert abs(saved["position"] - 6) < 0.25, saved
    print("Cmd+W closed the player and saved the final playback position.")
    sys.exit(0)
assert all(result[key] for key in ("playing", "videoDecoded", "videoRendered", "seek", "paused", "savedDelayRestored", "resumeRestored")), result
assert result["subtitleTracks"] >= 1 and result["subtitleCues"] == 3, result
assert abs(result["subtitleDelay"] - 0.5) < 0.001, result
assert not result["notice"], result
PY
