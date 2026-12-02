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
if [[ " $* " == *" --preview-test "* ]]; then
    cat > "$fixture_dir/preview-chapters.txt" <<'CHAPTERS'
;FFMETADATA1
[CHAPTER]
TIMEBASE=1/1000
START=0
END=7500
title=Cold open
[CHAPTER]
TIMEBASE=1/1000
START=7500
END=14000
title=Opening credits
[CHAPTER]
TIMEBASE=1/1000
START=14000
END=65000
title=Act two
CHAPTERS
    ffmpeg -nostdin -v error -f lavfi -i 'color=green:s=480x270:r=24:d=65' \
        -f lavfi -i "color=red:s=480x270:r=24:d=65,drawbox=color=blue:t=fill:enable='gte(t,7.5)',drawbox=color=yellow:t=fill:enable='between(t,28,40)'" \
        -i "$fixture_dir/preview-chapters.txt" -map 0:v -map 1:v -map_chapters 2 -c:v libx264 -preset ultrafast -g 24 \
        -disposition:v:0 0 -disposition:v:1 default "$fixture_dir/Preview.mkv"
    ffmpeg -nostdin -v error -i "$media_file" -map 0:a:0 -c copy "$fixture_dir/Preview audio.m4a"
    ffmpeg -nostdin -v error -ss 7.25 -i "$fixture_dir/Preview.mkv" -map 0:v:1 -map_chapters -1 -t 0.5 -c:v libx264 "$fixture_dir/Preview short.mp4"
    media_file="$fixture_dir/Preview.mkv"
fi
if [[ " $* " == *" --track-preferences-test "* ]]; then
    mv "$media_file" "$fixture_dir/Episode 1.mkv"
    media_file="$fixture_dir/Episode 1.mkv"
    ffmpeg -nostdin -v error -i "$media_file" -map 0:v -map 0:a:1 -map 0:a:0 -map 0:s:1 -map 0:s:0 \
        -c copy -y "$fixture_dir/Episode 2.mkv"
    ffmpeg -nostdin -v error -i "$media_file" -map 0:v -map 0:a:0 -map 0:s:0 \
        -c copy -y "$fixture_dir/English only.mkv"
    for episode in 3 4 5; do cp "$media_file" "$fixture_dir/Episode $episode.mkv"; done
fi
if [[ " $* " == *" --bookmarks-test "* || " $* " == *" --clip-export-test "* ]]; then
    cp "$media_file" "$fixture_dir/Another episode.mkv"
fi
if [[ " $* " == *" --media-keys-test "* ]]; then
    cp "$media_file" "$fixture_dir/A previous.mkv"
    cp "$media_file" "$fixture_dir/Z next.mkv"
fi
if [[ " $* " == *" --sleep-test "* ]]; then
    ffmpeg -nostdin -v error -i "$media_file" -map 0:a:0 -c:a copy -y "$fixture_dir/Audio only.m4a"
fi
if [[ " $* " == *" --completion-test "* || " $* " == *" --sleep-test "* ]]; then
    media_file="$fixture_dir/Short video.mp4"
    ffmpeg -nostdin -v error -f lavfi -i 'testsrc2=size=640x360:rate=24:duration=4' \
        -frames:v 96 -an -c:v libx264 -preset ultrafast -crf 28 -y "$media_file"
fi
if [[ " $* " == *" --pip-test "* ]]; then
    ffmpeg -nostdin -v error -i "$media_file" -map 0:a:0 -c:a copy -y "$fixture_dir/Audio only.m4a"
fi
for argument in "$@"; do
    if [ "$argument" = "--fullscreen-history-test" ]; then
        export PLAYER_HISTORY_FILE="$fixture_dir/History.json"
    fi
    if [ "$argument" = "--history-test" ] || [ "$argument" = "--episode-order-test" ]; then
        cp "$media_file" "$fixture_dir/Northern.Lights.S02E04.mkv"
        cp "$media_file" "$fixture_dir/Northern.Lights.S02E05.mkv"
        export PLAYER_HISTORY_FILE="$fixture_dir/History.json"
    fi
    if [ "$argument" = "--folder-test" ] || [ "$argument" = "--episodes-test" ]; then
        mv "$media_file" "$fixture_dir/Episode 2.mkv"
        media_file="$fixture_dir/Episode 2.mkv"
        cp "$media_file" "$fixture_dir/Episode 1.mkv"
        cp "$media_file" "$fixture_dir/Episode 10.mkv"
        cp "$media_file" "$fixture_dir/.hidden.mkv"
        mkdir "$fixture_dir/Subfolder.mkv"
    fi
done
if [[ " $* " == *" --features-test "* || " $* " == *" --next-file-test "* || " $* " == *" --next-file-keys-test "* || " $* " == *" --fullscreen-history-test "* || " $* " == *" --intro-test "* ]]; then
    cat > "$fixture_dir/chapters.txt" <<'CHAPTERS'
;FFMETADATA1
[CHAPTER]
TIMEBASE=1/1000
START=0
END=8000
title=Opening
[CHAPTER]
TIMEBASE=1/1000
START=8000
END=16000
title=Middle
[CHAPTER]
TIMEBASE=1/1000
START=16000
END=24000
title=Ending
CHAPTERS
    if [[ " $* " == *" --intro-test "* ]]; then
        python3 - "$fixture_dir/chapters.txt" <<'PY'
from pathlib import Path
import sys
path = Path(sys.argv[1])
# Use sub-millisecond boundaries to exercise paused seek timestamp rounding.
chapters = path.read_text().replace("START=16000\nEND=24000", "START=16000\nEND=20000")
chapters += "[CHAPTER]\nTIMEBASE=1/1000\nSTART=20000\nEND=24000\ntitle=After credits\n"
lines = []
for line in chapters.splitlines():
    if line.startswith(("START=", "END=")):
        name, value = line.split("=")
        timestamp = int(value) * 1000
        if value in ("8000", "20000"):
            timestamp += 42236
        line = f"{name}={timestamp}"
    lines.append(line.replace("TIMEBASE=1/1000", "TIMEBASE=1/1000000"))
path.write_text("\n".join(lines) + "\n")
PY
    fi
    ffmpeg -nostdin -v error -i "$fixture_dir/subtitles.srt" -c:s ass -y "$fixture_dir/styled.ass"
    ffmpeg -nostdin -v error -i "$media_file" -i "$fixture_dir/chapters.txt" -i "$fixture_dir/styled.ass" \
        -map 0 -map 2:s -map_chapters 1 -c copy -y "$fixture_dir/Episode 1.mkv"
    rm "$media_file"
    media_file="$fixture_dir/Episode 1.mkv"
    cp "$media_file" "$fixture_dir/Episode 2.mkv"
fi
./scripts/build-app.sh
if [[ " $* " == *" --render-test "* ]]; then
    export PLAYER_RENDER_STATS="$fixture_dir/render-stats.json"
fi
PLAYER_SMOKE_OUTPUT="$fixture_dir/result.json" python3 - "$media_file" "$@" <<'PY'
import os, subprocess, sys
visible = "--interaction-test" in sys.argv or "--next-file-test" in sys.argv or "--visible" in sys.argv or any(
    key.startswith("PLAYER_") and "SCREENSHOT" in key for key in os.environ)
if "--online-subtitles-test" in sys.argv or "--preferences-test" in sys.argv or "--headless" in sys.argv:
    visible = False
mode = [] if visible else ["--headless"]
args = [arg for arg in sys.argv[1:] if arg != "--visible"]
subprocess.run(["dist/Player.app/Contents/MacOS/Player", "--smoke-test", *mode, *args], check=True,
               timeout=60 if "--next-file-test" in sys.argv or "--pip-pointer-test" in sys.argv else 30)
if "--history-test" in sys.argv:
    subprocess.run(["dist/Player.app/Contents/MacOS/Player", "--smoke-test", *mode, "--history-relaunch-test"], check=True, timeout=30)
PY
python3 - "$fixture_dir/result.json" "$media_file" <<'PY'
import json, subprocess, sys
with open(sys.argv[1]) as f:
    result = json.load(f)
print(json.dumps(result, indent=2))
for key in ("renderChecks", "energyChecks", "fullscreenHistoryChecks", "episodeOrderChecks"):
    if key in result:
        assert result[key] and all(result[key].values()), result
        sys.exit(0)
if "episodeSidebarChecks" in result:
    assert result["episodeSidebarChecks"] and all(result["episodeSidebarChecks"].values()), result
    sys.exit(0)
if "clipExportChecks" in result:
    assert result["clipExportChecks"] and all(result["clipExportChecks"].values()), result
    sys.exit(0)
if "trackPreferenceChecks" in result:
    assert result["trackPreferenceChecks"] and all(result["trackPreferenceChecks"].values()), result
    sys.exit(0)
if "introChecks" in result:
    assert result["introChecks"] and all(result["introChecks"].values()), result
    sys.exit(0)
if "bookmarkChecks" in result:
    assert result["bookmarkChecks"] and all(result["bookmarkChecks"].values()), result
    sys.exit(0)
if "visualSyncChecks" in result:
    assert result["visualSyncChecks"] and all(result["visualSyncChecks"].values()), result
    sys.exit(0)
if "preferencesChecks" in result:
    assert result["preferencesChecks"] and all(result["preferencesChecks"].values()), result
    sys.exit(0)
if "onlineSubtitleChecks" in result:
    assert result["onlineSubtitleChecks"] and all(result["onlineSubtitleChecks"].values()), result
    sys.exit(0)
if "nextFileChecks" in result:
    assert result["nextFileChecks"] and all(result["nextFileChecks"].values()), result
    sys.exit(0)
if "fullscreenControlsChecks" in result:
    assert result["fullscreenControlsChecks"] and all(result["fullscreenControlsChecks"].values()), result
    sys.exit(0)
if "sleepChecks" in result:
    assert result["sleepChecks"] and all(result["sleepChecks"].values()), result
    sys.exit(0)
if "mediaKeyChecks" in result:
    assert result["mediaKeyChecks"] and all(result["mediaKeyChecks"].values()), result
    sys.exit(0)
if "completionChecks" in result:
    assert result["completionChecks"] and all(result["completionChecks"].values()), result
    sys.exit(0)
if "pipChecks" in result:
    assert result["pipChecks"] and all(result["pipChecks"].values()), result
    sys.exit(0)
if "previewChecks" in result:
    assert result["previewChecks"] and all(result["previewChecks"].values()), result
    sys.exit(0)
if "featureChecks" in result:
    assert result["featureChecks"] and all(result["featureChecks"].values()), result
    sys.exit(0)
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
