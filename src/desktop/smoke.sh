#!/bin/sh
set -eu
binary=${1:?usage: smoke.sh path/to/player [capture.png]}
here=$(cd "$(dirname "$0")" && pwd)
# A Mac bundle, run directly or through the launcher stage-macos.sh writes.
app=
case "$binary" in
    *.app/Contents/MacOS/*) app=${binary%/Contents/MacOS/*} ;;
    */test-player) app="$(dirname "$binary")/Player Dev.app" ;;
esac
tmp=$(mktemp -d)
working=
cleanup() {
    if [ -n "$working" ]; then kill "$working" 2>/dev/null || true; fi
    rm -rf "$tmp"
    if [ -n "$app" ]; then sh "$here/macos/unregister-thumbnails.sh" "$app"; fi
}
trap cleanup EXIT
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
cat > "$tmp/Episode 2.srt" <<'SUBTITLES'
1
00:00:00,100 --> 00:00:02,500
Opening line

2
00:00:03,000 --> 00:00:06,500
SUBTITLES
# Windows-1252 quotes and an accented vowel exercise sidecar decoding in sync and clip export.
# Keep enough bright glyphs for the pixel check even when the sync drawer
# shrinks the video to 236 px high and libass renders a compact fallback font.
printf 'Player subtitle check \223caf\351\224\nSecond line for the timing check\n' >> "$tmp/Episode 2.srt"
cat >> "$tmp/Episode 2.srt" <<'SUBTITLES'

3
00:00:07,000 --> 00:00:11,000
Closing line
SUBTITLES
cp "$tmp/Episode 2.mkv" "$tmp/Episode 10.mkv"
# What macOS leaves on a shared drive, and a note for a missing episode. Neither is an episode.
cp "$tmp/Episode 2.srt" "$tmp/._Episode 2.mkv"
cp "$tmp/Episode 2.srt" "$tmp/Episode 3.mkv.missing"
mkdir "$tmp/CJK"
cat > "$tmp/CJK/Chinese.srt" <<'SUBTITLES'
1
00:00:00,000 --> 00:00:03,000
国国国国

2
00:00:03,000 --> 00:00:06,000
一一一一
SUBTITLES
ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -i "$tmp/CJK/Chinese.srt" \
  -map 0:v -map 1:s -metadata:s:s:0 language=zho -c copy "$tmp/CJK/Embedded.mkv"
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
END=20000
title=Main
[CHAPTER]
TIMEBASE=1/1000
START=20000
END=32000
title=Outro
INTRO
ffmpeg -nostdin -loglevel error -stream_loop 2 -i "$tmp/Episode 2.mkv" -f ffmetadata -i "$tmp/intro.txt" \
  -map 0 -map_chapters 1 -t 32 -c copy "$tmp/Season 2/Intro.mkv"
ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -vn -c:a copy "$tmp/Season 2/Audio only.m4a"
# Two episodes with nothing in common but a 32-second opening, which starts after 2 seconds in one and after 5 in
# the other. Each has a new note every quarter of a second, in an order that doesn't repeat.
mkdir "$tmp/Pair"
notes() {
  printf 'aevalsrc=0.4*sin(2*PI*t*220*pow(2\,floor(24*mod(abs(sin((floor(t*4)+%s)*12.9898)*43758.5453)\,1))/12)):s=11025:d=%s' "$1" "$2"
}
for episode in 1 2; do
  ffmpeg -nostdin -loglevel error -f lavfi -i 'color=red:size=64x36:rate=5:duration=120' \
    -f lavfi -i "$(notes ${episode}000 $((3 * episode - 1)))" -f lavfi -i "$(notes 0 32)" -f lavfi -i "$(notes ${episode}500 90)" \
    -filter_complex '[1][2][3]concat=n=3:v=0:a=1[a]' -map 0:v -map '[a]' -t 120 \
    -c:v libx264 -preset ultrafast -pix_fmt yuv420p -c:a flac "$tmp/Pair/Pair S01E0$episode.mkv"
done
# A recording without a keyframe index, whose only keyframes are 12 seconds apart.
mkdir "$tmp/Broadcast"
ffmpeg -nostdin -loglevel error -i "$tmp/Season 2/Intro.mkv" -map 0:v -map 0:a:0 -c copy "$tmp/Broadcast/Recording.ts"
# FFmpeg doesn't name the layout of mono TTA, which its AAC encoder needs.
# The noise that starts after silence can keep the encoder of FFmpeg 9.1 busy forever.
mkdir "$tmp/Lossless"
ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -f lavfi -i 'aevalsrc=if(gte(t\,5)\,random(0)*2-1\,0):s=48000:d=12' \
  -map 0:v -map 1:a -c:v copy -c:a tta "$tmp/Lossless/Mono.mkv"
mkdir "$tmp/Music"
cp "$tmp/Season 2/Audio only.m4a" "$tmp/Music/Prelude.m4a"
cp "$tmp/Episode 2.mkv" "$tmp/Music/Scene.mkv"
cp "$tmp/Season 2/Audio only.m4a" "$tmp/Music/Unplayed.m4a"
ffmpeg -nostdin -loglevel error -f lavfi -i 'sine=frequency=110:duration=15' \
  -f lavfi -i 'color=orange:size=96x96:rate=1:duration=1' -map 0:a -map 1:v \
  -af "volume=0:enable='between(t,6,10)'" -metadata title=Daybreak -metadata artist="Elia West" -c:a libmp3lame -c:v mjpeg -disposition:v attached_pic "$tmp/Music/Tagged.mp3"
# A stream that lost its connection from 4 to 5.5 s, with tones at 1 and 8 s. They are
# inverted in one channel, which mono would silence.
mkdir "$tmp/Dropout"
ffmpeg -nostdin -loglevel error -f lavfi -i 'aevalsrc=0.8*sin(2*PI*1000*t)*(between(t\,1\,1.4)+between(t\,8\,8.4)):s=48000:d=12' -af 'pan=stereo|c0=c0|c1=-1*c0' -c:a aac -f mp4 "$tmp/stream.part"
ffmpeg -nostdin -loglevel error -i "$tmp/stream.part" -c copy -bsf:a 'noise=drop=gte(pts*tb\,4)*lt(pts*tb\,5.5)' "$tmp/Dropout/Stream.m4a"
# Short tones at known times for the waveform checks. FLAC keeps them exact. The second
# track is inverted in one channel, which mono would silence.
mkdir "$tmp/Sync"
tones() {
  printf 'aevalsrc=0.8*sin(2*PI*1000*t)*('
  for at in "$@"; do printf 'between(t\\,%s\\,%s+0.1)+' "$at" "$at"; done
  printf '0):s=48000:d=12'
}
ffmpeg -nostdin -loglevel error -f lavfi -i 'color=red:size=640x360:rate=24:duration=12' -f lavfi -i "$(tones 2.4 6.4 9.4)" -f lavfi -i "$(tones 3.1 8.1)" \
  -map 0:v -map 1:a -map 2:a -filter:a:1 'pan=stereo|c0=c0|c1=-1*c0' -metadata:s:a:0 title=Doors -metadata:s:a:1 title=Steps -vf "$filter" -c:v libx264 -preset ultrafast -pix_fmt yuv420p -c:a flac "$tmp/Sync/Bursts.mkv"
ffmpeg -nostdin -loglevel error -i "$tmp/Sync/Bursts.mkv" -map 0:v -c copy "$tmp/Sync/Silent.mkv"
# The audio stream starts 0.4 s after the video, so its tone at 6 s plays at 6.4 s.
ffmpeg -nostdin -loglevel error -i "$tmp/Sync/Silent.mkv" -itsoffset 0.4 -f lavfi -i "$(tones 6 | sed 's/d=12$/d=11.5/')" \
  -map 0:v -map 1:a -c:v copy -c:a flac "$tmp/Sync/Late.mkv"
# A recording whose sound starts 0.4 s after the picture and switches from stereo to 5.1
# at 4 s. TS files can be joined. Its tones play at 2.4, 6.4 and 9.4 s.
ffmpeg -nostdin -loglevel error -f lavfi -i 'color=red:size=64x36:rate=25:duration=4' -itsoffset 0.4 -f lavfi -i "$(tones 2 | sed 's/d=12$/d=3.6/')" \
  -c:v mpeg2video -c:a ac3 -ac 2 -f mpegts "$tmp/stereo.part"
ffmpeg -nostdin -loglevel error -f lavfi -i 'color=red:size=64x36:rate=25:duration=8' -f lavfi -i "$(tones 2.4 5.4 | sed 's/d=12$/d=8/')" \
  -af 'pan=5.1|FC=c0|FL=c0|FR=c0' -c:v mpeg2video -c:a ac3 -output_ts_offset 4 -f mpegts "$tmp/surround.part"
cat "$tmp/stereo.part" "$tmp/surround.part" > "$tmp/Sync/Switch.ts"
# Longer than one decoded buffer, with a single tone before the part being viewed.
ffmpeg -nostdin -loglevel error -f lavfi -i 'color=red:size=64x36:rate=1:duration=240' -f lavfi -i "$(tones 100 | sed 's/d=12$/d=240/')" \
  -c:v libx264 -preset ultrafast -pix_fmt yuv420p -c:a flac "$tmp/Sync/Long.mkv"
# The same with sound that can't be decoded from 140 s. FFmpeg only reports that if it doesn't
# also read much of the good part, so the picture needs keyframes to seek to. FFmpeg stores the
# sound ahead of a picture it has waited 10 s for, so on a busy machine it must wait longer.
ffmpeg -nostdin -loglevel error -i "$tmp/Sync/Long.mkv" -max_interleave_delta 0 -c:v libx264 -preset ultrafast -g 1 -c:a copy -bsf:a "noise=amount='if(gte(pts*tb,140),1,0)'" "$tmp/Sync/Damaged.mkv"
# The same with the sound 12 s later, but still stored where it was, so ahead of its picture.
ffmpeg -nostdin -loglevel error -i "$tmp/Sync/Damaged.mkv" -c copy -bsf:a 'setts=ts=TS+12/TB' -max_interleave_delta 1 "$tmp/Sync/Ahead.mkv"
# No sound at all from 60 to 160 s.
ffmpeg -nostdin -loglevel error -i "$tmp/Sync/Long.mkv" -c copy -bsf:a "noise=drop='between(pts*tb,60,160)'" "$tmp/Sync/Gap.mkv"
# Six minutes of speech-band bursts at irregular times. The subtitles were
# timed for a release 2.5% slower, so each line belongs at 0.975 × its time − 1 s.
awk -v srt="$tmp/Sync/Drift.srt" -v expr="$tmp/drift-expr.txt" 'function stamp(s) {
    return sprintf("%02d:%02d:%02d,%03d", int(s / 3600), int(s / 60) % 60, int(s) % 60, int((s - int(s)) * 1000))
  }
  BEGIN {
    srand(11); t = 3; n = 0; printf "0.6*sin(2*PI*700*t)*(" > expr
    while (t < 360) {
      len = 1 + rand() * 2.5; n++
      printf "%d\n%s --> %s\nLine %d\n\n", n, stamp(t), stamp(t + len), n > srt
      printf "between(t\\,%.3f\\,%.3f)+", t * 0.975 - 1, (t + len) * 0.975 - 1 > expr
      t += len + 0.4 + rand() * 5
    }
    printf "0):s=16000:d=360" > expr
  }'
ffmpeg -nostdin -loglevel error -f lavfi -i 'color=gray:size=64x36:rate=1:duration=360' -f lavfi -i "aevalsrc=$(cat "$tmp/drift-expr.txt")" \
  -c:v libx264 -preset ultrafast -pix_fmt yuv420p -c:a flac "$tmp/Sync/Drift.mkv"
cp "$tmp/Sync/Drift.mkv" "$tmp/Sync/Drift again.mkv"
cp "$tmp/Sync/Drift.srt" "$tmp/Sync/Drift again.srt"
cat > "$tmp/Sync/Bursts.srt" <<'SUBTITLES'
1
00:00:01,000 --> 00:00:02,000
Before the doors

2
00:00:06,100 --> 00:00:06,250
The second door
SUBTITLES
cp "$tmp/Sync/Bursts.srt" "$tmp/Sync/Silent.srt"
# Two subtitle tracks at once: episodes with English and Spanish lines, the last with English only,
# and six minutes of speech-band bursts with a few English lines in time, too few to check on
# their own, a Spanish sidecar from another release with every line 2 s late, and a silent audio track.
mkdir -p "$tmp/Dual/Episodes" "$tmp/Dual/Late"
dual() {
  printf '1\n00:00:00,000 --> 00:00:12,000\n%s\n' "$1" > "$tmp/Dual/$2"
}
dual 'BOTTOM ENGLISH LINE' english.srt
# Two rows, so the top line's margin is checked for the row that reaches highest.
# The second episode's has one, so both keep the same margin.
dual "$(printf 'TOP SPANISH LINE\nSECOND TOP ROW')" spanish1.srt
dual 'TOP SPANISH LINE' spanish2.srt
for number in 1 2; do
  ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -i "$tmp/Dual/english.srt" -i "$tmp/Dual/spanish$number.srt" \
    -map 0:v -map 0:a:0 -map 1:s -map 2:s -metadata:s:s:0 language=eng -metadata:s:s:1 language=spa -disposition:s:0 default \
    -c:v copy -c:a copy -c:s srt "$tmp/Dual/Episodes/Episode $number.mkv"
done
ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -i "$tmp/Dual/english.srt" \
  -map 0:v -map 0:a:0 -map 1:s -metadata:s:s:0 language=eng -disposition:s:0 default -c:v copy -c:a copy -c:s srt "$tmp/Dual/Episodes/Episode 3.mkv"
# A short cue, then one that nearly fills a row at size 80 in 1280×720, and may wrap with some fonts.
mkdir -p "$tmp/Dual/Wrap"
printf '1\n00:00:00,000 --> 00:00:05,000\nWait for me.\n\n2\n00:00:05,000 --> 00:00:12,000\nWill you still be here when I come back?\n' > "$tmp/Dual/wrap.srt"
ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -i "$tmp/Dual/english.srt" -i "$tmp/Dual/wrap.srt" \
  -map 0:v -map 0:a:0 -map 1:s -map 2:s -metadata:s:s:0 language=eng -metadata:s:s:1 language=spa -disposition:s:0 default \
  -c:v copy -c:a copy -c:s srt "$tmp/Dual/Wrap/Wait.mkv"
# A wide film, 2.39:1, whose bars are taller than the gap above the top line.
mkdir -p "$tmp/Dual/Wide"
ffmpeg -nostdin -loglevel error -f lavfi -i 'color=red:size=764x320:rate=24:duration=12' -i "$tmp/Dual/english.srt" -i "$tmp/Dual/spanish2.srt" \
  -map 0:v -map 1:s -map 2:s -metadata:s:s:0 language=eng -metadata:s:s:1 language=spa -disposition:s:0 default \
  -c:v libx264 -preset ultrafast -pix_fmt yuv420p -c:s srt "$tmp/Dual/Wide/Film.mkv"
rm "$tmp/Dual/english.srt" "$tmp/Dual/spanish1.srt" "$tmp/Dual/spanish2.srt" "$tmp/Dual/wrap.srt"
awk -v main="$tmp/Dual/main.srt" -v late="$tmp/Dual/Late/Show.es.srt" -v expr="$tmp/dual-expr.txt" 'function stamp(s) {
    return sprintf("%02d:%02d:%02d,%03d", int(s / 3600), int(s / 60) % 60, int(s) % 60, int((s - int(s)) * 1000))
  }
  BEGIN {
    srand(29); t = 3; n = 0; printf "0.6*sin(2*PI*700*t)*(" > expr
    while (t < 356) {
      len = 1 + rand() * 2.5; n++
      if (n % 8 == 1) printf "%d\n%s --> %s\nLine %d\n\n", n, stamp(t), stamp(t + len), n > main
      printf "%d\n%s --> %s\nLinea %d\n\n", n, stamp(t + 2), stamp(t + len + 2), n > late
      printf "between(t\\,%.3f\\,%.3f)+", t, t + len > expr
      t += len + 0.4 + rand() * 5
    }
    printf "0):s=16000:d=360" > expr
  }'
ffmpeg -nostdin -loglevel error -f lavfi -i 'color=gray:size=64x36:rate=1:duration=360' -f lavfi -i "aevalsrc=$(cat "$tmp/dual-expr.txt")" \
  -i "$tmp/Dual/main.srt" -f lavfi -i 'anullsrc=r=16000:cl=mono:d=360' -map 0:v -map 1:a -map 3:a -map 2:s \
  -metadata:s:s:0 language=eng -metadata:s:a:0 title=Speech -metadata:s:a:1 title=Silent \
  -c:v libx264 -preset ultrafast -pix_fmt yuv420p -c:a flac -c:s srt "$tmp/Dual/Late/Show.mkv"
rm "$tmp/Dual/main.srt" "$tmp/dual-expr.txt"
# Steady tones for crossfade. Every file in a folder sounds different.
mkdir -p "$tmp/Blend/Short" "$tmp/Blend/Broken" "$tmp/Blend/Hidden" "$tmp/Blend/Cut" "$tmp/Blend/Gone"
tone() { ffmpeg -nostdin -loglevel error -f lavfi -i "aevalsrc=0.8*sin(2*PI*$1*t):s=48000:d=$2" "$3"; }
tone 400 20 "$tmp/Blend/1 First.flac"
tone 610 20 "$tmp/Blend/2 Second.flac"
for short in 1 2 3; do tone "${short}00" 4 "$tmp/Blend/Short/$short.flac"; done
tone 400 8 "$tmp/Blend/Broken/1.flac"
echo 'not audio' > "$tmp/Blend/Broken/2.flac"
cp "$tmp/Blend/Broken/1.flac" "$tmp/Blend/Hidden/1.flac"
# A download that stopped after the header.
cp "$tmp/Blend/Broken/1.flac" "$tmp/Blend/Cut/1.flac"
head -c 9000 "$tmp/Blend/Broken/1.flac" > "$tmp/Blend/Cut/2.flac"
cp "$tmp/Blend/Broken/1.flac" "$tmp/Blend/Gone/1.flac"
cp "$tmp/Blend/Short/2.flac" "$tmp/Blend/Gone/2.flac"
# Two languages in each track.
mkdir "$tmp/Blend/Languages"
for number in 1 2; do
  ffmpeg -nostdin -loglevel error -f lavfi -i 'sine=frequency=400:duration=12' -f lavfi -i 'sine=frequency=610:duration=12' -map 0 -map 1 \
    -metadata:s:a:0 language=eng -metadata:s:a:1 language=spa -c:a aac "$tmp/Blend/Languages/$number.m4a"
done
# The sleep timer's own folder: three short videos, and three steady tones that blend.
mkdir -p "$tmp/Sleep/Tones"
for number in 1 2 3; do cp "$tmp/Episode 2.mkv" "$tmp/Sleep/$number.mkv"; done
tone 400 14 "$tmp/Sleep/Tones/1.flac"
tone 610 14 "$tmp/Sleep/Tones/2.flac"
tone 520 14 "$tmp/Sleep/Tones/3.flac"
# 30 seconds whose dense start makes mpv estimate a shorter length: an MP3 that doesn't
# store its length, and a variable-bitrate AAC. Crossfade and the sleep timer need the real end.
mkdir -p "$tmp/Blend/Estimated" "$tmp/Sleep/Estimated"
ffmpeg -nostdin -loglevel error -f lavfi -i 'anoisesrc=d=6:a=0.5' -f lavfi -i 'sine=f=300:d=24,volume=0.05' \
  -filter_complex '[0][1]concat=n=2:v=0:a=1' -ac 2 "$tmp/Blend/estimated.wav"
ffmpeg -nostdin -loglevel error -i "$tmp/Blend/estimated.wav" -c:a libmp3lame -q:a 2 -write_xing 0 "$tmp/Blend/Estimated/1 Jingle.mp3"
tone 610 20 "$tmp/Blend/Estimated/2 Next.flac"
tone 400 10 "$tmp/Blend/Estimated/0 Before.flac"
cp "$tmp/Blend/Estimated/1 Jingle.mp3" "$tmp/Sleep/Estimated/Jingle.mp3"
ffmpeg -nostdin -loglevel error -i "$tmp/Blend/estimated.wav" -c:a aac -q:a 1 "$tmp/Sleep/Estimated/Jingle.aac"
rm "$tmp/Blend/estimated.wav"
# A sound output that goes away and comes back.
mkdir "$tmp/Output"
ffmpeg -nostdin -loglevel error -stream_loop 4 -i "$tmp/Episode 2.mkv" -map 0:v -map 0:a:0 -c copy "$tmp/Output/Video.mkv"
ffmpeg -nostdin -loglevel error -i "$tmp/Output/Video.mkv" -map 0:v -c copy "$tmp/Output/Silent.mkv"
# Sound at 3-5 s, then silence. At 44.1 kHz most frames fall between two samples. mpv then always has the sound
# ready while paused. When they line up, a rounding error can make it wait instead.
ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -f lavfi -i 'aevalsrc=0.5*sin(2*PI*440*t)*between(t\,3\,5):s=44100:d=12' \
  -map 0:v -map 1:a -c:v copy -c:a flac "$tmp/Output/Order.mkv"
tone 400 20 "$tmp/Output/1.flac"
tone 610 20 "$tmp/Output/2.flac"
# Audio tracks nothing can decode: AC-3 relabelled as AC-4, and Vorbis whose headers are damaged.
mkdir "$tmp/Undecodable"
undecodable() {
  name=$1
  shift
  ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -map 0:a:0 -map 0:a:0 -map 0:a:0 -map 0:v? -t 12 \
    -metadata:s:a title= -metadata:s:a:0 language=eng -metadata:s:a:1 language=spa -metadata:s:a:2 language=fra "$@" -y "$tmp/undecodable.${name##*.}"
  LC_ALL=C sed -e 's/ac-3/ac-4/g' -e 's/vorbis/vorbiz/g' "$tmp/undecodable.${name##*.}" > "$tmp/Undecodable/$name"
  rm "$tmp/undecodable.${name##*.}"
}
undecodable First.mp4 -c:v copy -c:a ac3 -c:a:2 aac
undecodable Middle.mp4 -c:v copy -c:a aac -c:a:1 ac3
undecodable None.mp4 -c:v copy -c:a ac3
undecodable Damaged.mkv -c:v copy -c:a aac -c:a:0 vorbis -strict -2
undecodable Song.m4a -vn -c:a aac -c:a:1 ac3
undecodable 'Damaged song.mkv' -vn -c:a aac -c:a:0 vorbis -strict -2
# Videos at different loudness, one with a quiet and a loud stream, one silent, and a song.
mkdir "$tmp/Loudness"
loud() {
  ffmpeg -nostdin -loglevel error -f lavfi -i 'color=gray:size=64x36:rate=5:duration=12' \
    -f lavfi -i "aevalsrc=$1*sin(2*PI*440*t)|$1*sin(2*PI*440*t):s=48000:d=12" \
    -c:v libx264 -preset ultrafast -pix_fmt yuv420p -c:a flac "$tmp/Loudness/$2"
}
loud 0.04 'Episode 1.mkv'
loud 0.5 'Episode 2.mkv'
ffmpeg -nostdin -loglevel error -i "$tmp/Loudness/Episode 1.mkv" -i "$tmp/Loudness/Episode 2.mkv" \
  -map 0:v -map 0:a -map 1:a -metadata:s:a:0 title=Quiet -metadata:s:a:1 title=Loud -c copy "$tmp/Loudness/Episode 3.mkv"
loud 0 'Episode 4.mkv'
ffmpeg -nostdin -loglevel error -f lavfi -i 'aevalsrc=0.5*sin(2*PI*440*t):s=48000:d=12' -c:a aac "$tmp/Loudness/Theme.m4a"
# No sound, a picture every 0.5 s up to 20 s and every 8 s after that. The last one, at 56 s, stays for 4 s.
mkdir "$tmp/Sparse"
ffmpeg -nostdin -loglevel error -f lavfi -i 'testsrc2=size=320x180:rate=2:duration=60' -vf "select='lt(t,20)+not(mod(n,16))'" -fps_mode vfr \
  -c:v libx264 -preset ultrafast -pix_fmt yuv420p -bsf:v "setts=duration='if(gte(PTS*TB,55.9),4/TB,DURATION)'" "$tmp/Sparse/Pictures.mp4"
# Two subtitle tracks with a line each second.
mkdir "$tmp/Tracks"
for track in A B; do
  for second in $(seq 0 59); do
    printf '%d\n00:00:%02d,000 --> 00:00:%02d,900\n%s%d\n\n' $((second + 1)) "$second" "$second" "$track" "$second"
  done > "$tmp/Tracks/$track.srt"
done
ffmpeg -nostdin -loglevel error -f lavfi -i 'color=gray:size=320x180:rate=4:duration=60' -i "$tmp/Tracks/A.srt" -i "$tmp/Tracks/B.srt" \
  -map 0:v -map 1:s -map 2:s -metadata:s:s:0 language=eng -metadata:s:s:1 language=spa -c:v libx264 -preset ultrafast -g 4 \
  -pix_fmt yuv420p -c:s srt "$tmp/Tracks/Lines.mkv"
# No sound and one keyframe, the first picture. Its noise makes it large, so mpv has something to read again after a track change.
box='drawbox=x=320:y=0:w=640:h=480:t=fill:color'
printf '1\n00:00:00,000 --> 00:01:00,000\nSubtitle\n' | ffmpeg -loglevel error -f srt -i - \
  -f lavfi -i "color=gray:size=1280x720:rate=2:duration=60,noise=alls=90,$box=blue,$box=red:enable='gte(t,29.9)',$box=lime:enable='gte(t,47.9)'" \
  -map 1:v -map 0:s -map 0:s -metadata:s:s:0 language=eng -metadata:s:s:1 language=spa -c:v libx264 -preset ultrafast -qp 12 \
  -g 9999 -keyint_min 9999 -sc_threshold 0 -pix_fmt yuv420p -c:s srt "$tmp/Tracks/One keyframe.mkv"
# Files that end earlier than they say: downloads that stopped, and one with only zeros after that. The first video and
# the first song are whole, though a subtitle line lasts 3 s longer, and a quiet start makes the song's estimate too long.
mkdir -p "$tmp/Early/Songs"
stop() { head -c $(($(wc -c < "$1") * 2 / 5)) "$1"; }
box='drawbox=x=110:y=40:w=100:h=100:t=fill:color'
ffmpeg -nostdin -loglevel error -f lavfi -i "testsrc2=size=320x180:rate=24:duration=34,$box=red,$box=blue:enable='gte(t,12.5)'" \
  -c:v libx264 -preset ultrafast -crf 12 -g 12 -pix_fmt yuv420p "$tmp/Early/5 Whole.mkv"
ffmpeg -nostdin -loglevel error -i "$tmp/Early/5 Whole.mkv" -c copy -movflags +faststart "$tmp/whole.mp4"
stop "$tmp/Early/5 Whole.mkv" > "$tmp/Early/2 Cut.mkv"
stop "$tmp/whole.mp4" > "$tmp/Early/3 Cut.mp4"
rm "$tmp/whole.mp4"
# A silent recording whose last picture stays for 20 s.
ffmpeg -nostdin -loglevel error -f lavfi -i 'testsrc2=size=320x180:rate=24:duration=4' -c:v libx264 -preset ultrafast -pix_fmt yuv420p \
  -bsf:v "setts=duration='if(gte(PTS*TB,3.95),20/TB,DURATION)'" "$tmp/Early/6 Still.mp4"
{ cat "$tmp/Early/2 Cut.mkv"; head -c "$(wc -c < "$tmp/Early/2 Cut.mkv")" /dev/zero; } > "$tmp/Early/4 Zeros.mkv"
printf '1\n00:00:10,000 --> 00:00:15,000\nLonger than the video\n' | ffmpeg -loglevel error -i "$tmp/Episode 2.mkv" -f srt -i - \
  -map 0:v -map 0:a:0 -map 1:s -c copy "$tmp/Early/1 Subtitle.mkv"
ffmpeg -nostdin -loglevel error -f lavfi -i 'sine=f=300:d=3,volume=0.05' -f lavfi -i 'anoisesrc=d=9:a=0.5' \
  -filter_complex '[0][1]concat=n=2:v=0:a=1' -ac 2 -c:a libmp3lame -q:a 2 -write_xing 0 "$tmp/Early/Songs/1 Estimate.mp3"
tone 400 20 "$tmp/Early/Songs/3 Whole.flac"
stop "$tmp/Early/Songs/3 Whole.flac" > "$tmp/Early/Songs/2 Cut.flac"
# Three episodes that are the same, to skip from one to the next.
mkdir "$tmp/Outros"
for episode in 1 2 3; do cp "$tmp/Season 2/Intro.mkv" "$tmp/Outros/$episode.mkv"; done
# A download with its index at the start that stopped before its second chapter, and whole files to jump to the end of.
mkdir -p "$tmp/Jumps/Whole"
printf ';FFMETADATA1\n[CHAPTER]\nTIMEBASE=1/1\nSTART=0\nEND=20\ntitle=First\n[CHAPTER]\nTIMEBASE=1/1\nSTART=20\nEND=34\ntitle=Second\n' > "$tmp/chapters.txt"
ffmpeg -nostdin -loglevel error -i "$tmp/Early/5 Whole.mkv" -f lavfi -i 'sine=f=440:d=34' -i "$tmp/chapters.txt" -map 0:v -map 1:a -map_chapters 2 \
  -c:v copy -c:a aac -movflags +faststart "$tmp/Jumps/2 Whole.mp4"
rm "$tmp/chapters.txt"
stop "$tmp/Jumps/2 Whole.mp4" > "$tmp/Jumps/1 Cut.mp4"
mkdir "$tmp/Jumps/Sound"
ffmpeg -nostdin -loglevel error -i "$tmp/Jumps/2 Whole.mp4" -map 0:v -map 0:a -map_chapters -1 -c copy "$tmp/whole.mkv"
stop "$tmp/whole.mkv" > "$tmp/Jumps/Sound/Cut.mkv"
rm "$tmp/whole.mkv"
# The picture of these ends after 4 s, and their sound after 16 s.
mkdir "$tmp/Jumps/Music"
for longer in "1 Longer.mkv" "2 Longer.mp4"; do
  ffmpeg -nostdin -loglevel error -t 4 -i "$tmp/Early/5 Whole.mkv" -f lavfi -i 'sine=f=440:d=16' -map 0:v -map 1:a -c:v copy -c:a aac "$tmp/Jumps/Music/$longer"
done
cp "$tmp/Jumps/2 Whole.mp4" "$tmp/Jumps/Music/3 Last.mp4"
cp "$tmp/Jumps/2 Whole.mp4" "$tmp/Jumps/Whole/1 Sound.mp4"
cp "$tmp/Early/5 Whole.mkv" "$tmp/Jumps/Whole/2 Silent.mkv"
ffmpeg -nostdin -loglevel error -i "$tmp/Jumps/2 Whole.mp4" -t 1 -map 0:v -map 0:a -map_chapters -1 -c copy "$tmp/Jumps/Whole/3 Short.mp4"
cp "$tmp/Early/1 Subtitle.mkv" "$tmp/Jumps/Whole/4 Longer.mkv"
cp "$tmp/Early/Songs/3 Whole.flac" "$tmp/Jumps/Whole/6 Song.flac"
cp "$tmp/Early/Songs/3 Whole.flac" "$tmp/Jumps/Whole/9 Last.flac"
# At this sample rate mpv finds nothing at the exact end of the song.
ffmpeg -nostdin -loglevel error -i "$tmp/Early/Songs/3 Whole.flac" -c:a flac -ar 44100 "$tmp/Jumps/Whole/8 Song.mkv"
cp "$tmp/Jumps/Whole/8 Song.mkv" "$tmp/Jumps/Music/4 Song.mkv"
ffmpeg -nostdin -loglevel error -i "$tmp/Early/Songs/3 Whole.flac" -c:a aac "$tmp/Jumps/Whole/7 Song.m4a"
cp "$tmp/Jumps/2 Whole.mp4" "$tmp/Jumps/Whole/5 Last.mp4"
# A video followed by a song in one folder.
mkdir "$tmp/Loudness/Mixed"
ffmpeg -nostdin -loglevel error -i "$tmp/Loudness/Episode 1.mkv" -c:v copy -c:a aac "$tmp/Loudness/Mixed/01.mp4"
cp "$tmp/Loudness/Theme.m4a" "$tmp/Loudness/Mixed/02.m4a"
# A video behind an audio suffix.
ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -map 0:v -map 0:a:0 -c copy -f mp4 "$tmp/Blend/Hidden/2.m4a"
# Episodes with something to look for. The last one has no text.
mkdir "$tmp/Lantern Quay"
episode() {
    ffmpeg -loglevel error -i "$tmp/Episode 2.mkv" -f srt -i - -map 0:v -map 0:a:0 -map 1:s -c copy \
      -metadata:s:s:0 language=eng "$tmp/Lantern Quay/Lantern Quay $1.mkv"
}
episode "S01E01 First Light" <<'LINES'
1
00:00:02,500 --> 00:00:03,500
Who gave you the key to the lighthouse?

2
00:00:04,500 --> 00:00:05,500
Not before slack water.

3
00:00:07,500 --> 00:00:08,500
The lighthouse was never locked,

4
00:00:08,600 --> 00:00:09,500
there is no key.
LINES
episode "S01E02 Slack Water" <<'LINES'
1
00:00:03,500 --> 00:00:04,500
Leave the lighthouse key under the third step.

2
00:00:09,500 --> 00:00:11,000
The whole harbour heard it.
LINES
ffmpeg -nostdin -loglevel error -i "$tmp/Episode 2.mkv" -map 0:v -map 0:a:0 -c copy "$tmp/Lantern Quay/Lantern Quay S01E03.mkv"
# What each job leaves when Player crashes, with the note that says where. A folder without a note
# can belong to an older Player. In a source build, another Player is still working too.
native() { if command -v cygpath > /dev/null; then cygpath -am "$1"; else echo "$1"; fi; }
mkdir -p "$tmp/Jobs" "$tmp/Crashed/player-speech-OldOne"
for job in player-speech player-translate player-qt-update .player-clip .player-model; do
    folder=$tmp/Crashed/$job-aBcDeF
    mkdir "$folder"
    echo half > "$folder/output.part"
    printf %s "$(native "$folder")" > "$tmp/Jobs/note$job"
done
PLAYER_QT_JOB_NOTES=$(native "$tmp/Jobs")
export PLAYER_QT_JOB_NOTES
if [ -x "$(dirname "$binary")/job-folder-tests" ]; then
    "$(dirname "$binary")/job-folder-tests" work "$PLAYER_QT_JOB_NOTES" "$(native "$tmp/Crashed")/player-speech-XXXXXX" > "$tmp/working.txt" &
    working=$!
    until [ -s "$tmp/working.txt" ] || ! kill -0 "$working"; do sleep 0.1; done
fi
# Source builds exercise the process handoff with a controlled decoder.
# Installed packages still run the menu, consent and model setup checks.
if [ -z "${PLAYER_QT_SOAK_SECONDS:-}" ]; then
    kind=ui
    if [ -x "$(dirname "$binary")/local-transcription-tests" ]; then kind=fixture; fi
    PLAYER_QT_TRANSCRIPTION_TEST="$kind" "$binary" --headless "$tmp/Episode 2.mkv"
    kind=ui
    if [ -x "$(dirname "$binary")/local-translation-tests" ]; then kind=fixture; fi
    PLAYER_QT_TRANSLATION_TEST="$kind" "$binary" --headless "$tmp/Episode 2.mkv"
    if [ "$#" -ge 2 ]; then
        PLAYER_QT_LINES_TEST=1 "$binary" --headless --capture "$2" "$tmp/Lantern Quay/Lantern Quay S01E02 Slack Water.mkv"
    else
        PLAYER_QT_LINES_TEST=1 "$binary" --headless "$tmp/Lantern Quay/Lantern Quay S01E02 Slack Water.mkv"
    fi
    PLAYER_QT_LOOK_UP_TEST=1 "$binary" --headless "$tmp/Episode 2.mkv"
    # Plays from a drive and then works with its files, and notes what the window's thread asks it. The drive stops
    # answering now and then. An installed package has no stand-ins to make subtitles with.
    watch=$(ls "$(dirname "$binary")"/drive-watch.* 2>/dev/null || true)
    for part in opening work; do
        drive="$tmp/Drive for $part/Watched drive"
        mkdir -p "$drive/Songs"
        for number in 1 2 3; do cp "$tmp/Episode 2.mkv" "$drive/Show S01E0$number.mkv"; done
        for name in "Show S01E01" Extra Kept; do cp "$tmp/Episode 2.srt" "$drive/$name.srt"; done
        cp "$tmp/Blend/Short/1.flac" "$tmp/Blend/Short/2.flac" "$drive/Songs/"
        cp -R "$tmp/Blend/Languages" "$drive/"
        if [ $part = opening ]; then
            PLAYER_QT_DRIVE_TEST="$(native "$(cd "$drive" && pwd -P)")"
            export PLAYER_QT_DRIVE_TEST
        else
            unset PLAYER_QT_DRIVE_TEST
            [ -x "$(dirname "$binary")/local-transcription-tests" ] && [ -x "$(dirname "$binary")/local-translation-tests" ] || continue
            mkdir "$drive/Shots" "$drive/Moved"
            cp "$tmp/Episode 2.mkv" "$drive/Moved/Show S01E03.mkv"
            PLAYER_QT_DRIVE_WORK_TEST="$(native "$(cd "$drive" && pwd -P)")"
            export PLAYER_QT_DRIVE_WORK_TEST PLAYER_QT_TRANSCRIPTION_TEST=fixture PLAYER_QT_TRANSLATION_TEST=fixture
        fi
        rm -f "$tmp/watch.txt"
        # macOS drops these for the system's own programs, so set them only for Player.
        PLAYER_WATCHED_FOLDER="/Watched drive/" PLAYER_WATCH_NOTES="$tmp/watch.txt" LD_PRELOAD="$watch" DYLD_INSERT_LIBRARIES="$watch" \
            "$binary" --headless "$tmp/Episode 2.mkv"
        [ -n "$watch" ] || continue
        if [ "$(head -1 "$tmp/watch.txt")" != watching ]; then echo "FAIL nothing watched the window's thread" >&2; exit 1; fi
        if [ "$(wc -l < "$tmp/watch.txt")" -gt 1 ]; then
            echo "FAIL the window's thread asked a drive about a file:" >&2
            head -60 "$tmp/watch.txt" >&2
            exit 1
        fi
        echo "PASS the window's thread never asks a drive about a file ($part)"
    done
    unset PLAYER_QT_DRIVE_WORK_TEST PLAYER_QT_TRANSCRIPTION_TEST PLAYER_QT_TRANSLATION_TEST
    # Quits while a drive doesn't answer, once with mpv waiting for it and once with History, while someone looks at a
    # line of another episode, and while Player asks about subtitles it's creating. An installed package has no stand-in
    # to create them with.
    for waiting in video history look-up question; do
        if [ $waiting = question ]; then
            [ -x "$(dirname "$binary")/local-translation-tests" ] || continue
            export PLAYER_QT_TRANSLATION_TEST=fixture
        fi
        mkdir "$tmp/Quit $waiting"
        folder=$(native "$tmp/Quit $waiting")
        TMPDIR=$folder TMP=$folder TEMP=$folder SystemTemp=$folder PLAYER_QT_QUIT_TEST=$waiting \
            "$binary" --headless "$tmp/Episode 2.mkv" &
        quitting=$!
        seconds=0
        while kill -0 "$quitting" 2>/dev/null && [ "$seconds" -lt 90 ]; do sleep 1; seconds=$((seconds + 1)); done
        if kill -9 "$quitting" 2>/dev/null; then echo "FAIL Player waited for an answer when it quit ($waiting)" >&2; exit 1; fi
        wait "$quitting"
    done
    unset PLAYER_QT_TRANSLATION_TEST
    # Player had no time to delete the settings of this run. They're complete, and so is History.
    for saved in '^[0-9a-f]*=.*position[^0-9]*7[^0-9]' '^recent=.*position[^0-9]*7[^0-9]' '^volume=37' '^saveBesideMedia=true'; do
        if ! grep -rq "$saved" "$tmp/Quit video"; then echo "FAIL Player quit without saving $saved" >&2; exit 1; fi
    done
    echo "PASS Player quits while a drive doesn't answer, with everything saved"
    # Opens videos at their saved place and looks at every picture. Each one has its number in 11 blocks, and the
    # episode in two more. The last video has a single keyframe, so a jump takes longer there.
    mkdir -p "$tmp/First picture/Show"
    for second in $(seq 0 59); do
        printf '%d\n00:00:%02d,000 --> 00:00:%02d,900\nLine %d\n\n' $((second + 1)) "$second" "$second" "$second"
    done > "$tmp/First picture/Lines.srt"
    for number in 1 2 3; do
        filter='drawbox=x=0:y=180:w=640:h=180:color=blue:t=fill'
        for bit in 0 1 2 3 4 5 6 7 8 9 10; do
            filter="$filter,drawbox=x=$((40 + 40 * bit)):y=200:w=40:h=40:color=lime:t=fill:enable='bitand(n,$((1 << bit)))'"
        done
        for bit in 0 1; do
            if [ $(((number >> bit) & 1)) = 1 ]; then filter="$filter,drawbox=x=$((480 + 40 * bit)):y=200:w=40:h=40:color=lime:t=fill"; fi
        done
        if [ $number = 3 ]; then keyframes=9999; else keyframes=48; fi
        ffmpeg -nostdin -loglevel error -f lavfi -i 'color=red:size=640x360:rate=24:duration=60' -f lavfi -i 'sine=frequency=440:duration=60' \
            -i "$tmp/First picture/Lines.srt" -map 0:v -map 1:a -map 1:a -map 2:s -map 2:s -metadata:s:a:0 language=eng -metadata:s:a:1 language=spa \
            -metadata:s:s:0 language=eng -metadata:s:s:1 language=spa -vf "$filter" -c:v libx264 -preset ultrafast -g $keyframes -keyint_min $keyframes \
            -sc_threshold 0 -pix_fmt yuv420p -c:a aac -ac 2 -c:s srt "$tmp/First picture/Show/Show S01E0$number.mkv"
    done
    # One whose download stopped, and a video and a song whose sound changes sides after 30 s.
    mkdir "$tmp/First picture/Cut" "$tmp/First picture/Sound"
    stop "$tmp/First picture/Show/Show S01E01.mkv" > "$tmp/First picture/Cut/Show S01E01.mkv"
    ffmpeg -nostdin -loglevel error -i "$tmp/First picture/Show/Show S01E01.mkv" -f lavfi \
        -i "aevalsrc='0.4*sin(2*PI*440*t)*lt(t,30)|0.4*sin(2*PI*440*t)*between(t,30,31)':s=48000:d=60" \
        -map 0:v -map 1:a -c:v copy -c:a flac "$tmp/First picture/Sound/Video.mkv" -map 1:a "$tmp/First picture/Sound/Song.flac"
    PLAYER_QT_FIRST_PICTURE_TEST=$(native "$tmp/First picture/Show") "$binary" --headless "$tmp/Episode 2.mkv"
    # Continues files in the moment they end, also after a crossfade, and jumps or plays right after single frame steps.
    mkdir "$tmp/First picture/Songs"
    for number in 1 2; do cp "$tmp/Blend/Broken/1.flac" "$tmp/First picture/Songs/$number.flac"; done
    PLAYER_QT_CONTINUE_TEST=$(native "$tmp/First picture") "$binary" --headless "$tmp/Episode 2.mkv"
    # Files that somebody paused stay at their end until play, however busy the window is.
    PLAYER_QT_PAUSED_END_TEST=$(native "$tmp/Jumps/Whole") "$binary" --headless "$tmp/Episode 2.mkv"
    # The size of the text next to the picture, with every panel and three shapes of video, and in saved pictures. The
    # noise makes a picture take longer to save.
    mkdir "$tmp/Sizes"
    for video in "Wide 1912x800" "Standard 640x360" "Narrow 480x360" "Styled 956x400"; do
        name=${video% *}
        ffmpeg -nostdin -loglevel error -f lavfi -i "color=0x204080:size=${video#* }:rate=5:duration=30,noise=alls=20" \
            -f lavfi -i 'sine=f=300:d=30' -c:v libx264 -preset ultrafast -pix_fmt yuv420p -c:a aac "$tmp/Sizes/$name.mkv"
        printf '1\n00:00:00,000 --> 00:00:30,000\nI see the line as usual\n' > "$tmp/Sizes/$name.srt"
    done
    ffmpeg -nostdin -loglevel error -i "$tmp/Sizes/Styled.srt" "$tmp/Sizes/Styled.ass"
    rm "$tmp/Sizes/Styled.srt"
    PLAYER_QT_SUBTITLE_SIZE_TEST=$(native "$tmp/Sizes") "$binary" --headless "$tmp/Episode 2.mkv"
fi
if [ -n "${PLAYER_QT_SOAK_SECONDS:-}" ]; then
    "$binary" --headless --soak "$PLAYER_QT_SOAK_SECONDS" "$tmp/Episode 2.mkv"
elif [ "$#" -ge 2 ]; then
    "$binary" --headless --capture "$2" "$tmp/Episode 2.mkv"
else
    "$binary" --headless "$tmp/Episode 2.mkv"
fi
if [ -n "$working" ]; then
    kill "$working"
    wait "$working" 2> /dev/null || true
    working=
    folder=$(tr -d '\r' < "$tmp/working.txt")
    test -f "$folder/output.part" || { echo "FAIL Player deleted the folder of a job that another Player was working on" >&2; exit 1; }
    rm -r "$folder"
fi
if [ "$(ls -A "$tmp/Crashed")" != player-speech-OldOne ]; then
    echo "FAIL Player left folders of crashed jobs, or deleted one that isn't noted:" >&2
    ls -A "$tmp/Crashed" >&2
    exit 1
fi
echo "PASS folders of crashed jobs are gone, and nothing else"
