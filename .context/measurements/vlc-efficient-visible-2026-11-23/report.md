# Player Efficient versus VLC — visible playback, November 23, 2026

## Result

VLC remains lighter in a matched visible fullscreen test. **Player Efficient uses 29.7% more CPU and 2.55× the per-process GPU execution time of VLC.** The CPU difference is 2.76 percentage points of one core.

| Metric | Player Efficient | VLC 3.0.24 |
|---|---:|---:|
| CPU mean, % of one core | 12.04% | 9.29% |
| CPU trial range | 11.73–12.44% | 9.25–9.35% |
| GPU execution time / wall time mean | 5.32% | 2.08% |
| GPU trial range | 5.30–5.34% | 2.07–2.09% |

The earlier matched visible comparison, using Player's original quality settings, found a 64% CPU gap and 4.41× GPU execution time versus VLC. The gap is substantially smaller now. These comparisons were conducted at different times, so they are not a tightly controlled before/after experiment isolating the quality change. Current Player measurements are approximately 27% lower in CPU and 44% lower in GPU execution time than that earlier Player run; VLC's results also changed slightly.

## Matched workload

- Three alternating pairs, Player 1 → VLC 1 → Player 2 → VLC 2 → Player 3 → VLC 3. Each capture lasts approximately 40.2 seconds, after a seek to 30 seconds and at least five seconds settling. The apps are playing roughly the same 35–75-second scene; GUI interaction introduces small start-time differences for Player.
- Both full installed applications, **visible, foreground, and fullscreen**, with 1512×949-point windows on the same display (3024×1898 backing pixels). The apps are closed between runs so only one is playing. No headless harness, forced draw driver, renderer-counter wrappers, or app benchmark mode is involved.
- Every one of the **54 checkpoints** confirms the measured app is active, its fullscreen window is onscreen at the matched dimensions, and the Mac is on AC power. All intermediate CPU and process GPU counters are valid and monotonic.
- Same local copied excerpt as the earlier VLC comparison: `/tmp/player-vlc-comparison/Playback comparison.mkv`, 720×404 H.264 at 24000/1001 fps, AAC audio and an English SubRip subtitle track, 180.846 seconds. Neither the original episode nor the video encoding was changed.
- Both apps muted. Player's Efficient setting was verified in Settings and in the persisted preferences captured for every trial. Automatic was not selected, because on AC it intentionally selects High Quality.
- Player uses its regular UI, Finder/Now Playing integration, and installed preferences. It was restarted before measurement to load the installed automatic-quality build. The loaded executable path was separately verified on the final run.
- VLC uses a fresh configuration with hardware decoding, first subtitle track, native fullscreen, muted output, title OSD disabled, and local RC/statistics logging. Startup logs confirm VideoToolbox H.264 decoding and `caopengllayer` output in each run. This is the same VLC configuration used in the earlier comparison.
- Player is configured for `hwdec=auto-safe`; the same clip used VideoToolbox in the recent headless tests. The normal app does not expose a live decoder query or frame-drop counter, so neither was independently queried during these visible captures.

## Playback verification and limits

Player's video-playback assertion remained active at all 27 Player checkpoints. The UI showed playback after each seek. VLC advanced through the segment and reported more than 900 additional displayed frames and zero additional lost frames in each trial. Its RC statistics bracket a slightly longer period than the CPU/GPU sampler; displayed-frame statistics represent pipeline output, not independent confirmation of physical screen presentation. No zero-drop claim is made for Player's normal app because its drop count is not exposed.

CPU is elapsed process user+system time converted with the live Mach timebase. GPU is the process's accumulated IORegistry GPU time divided by wall time, not the percentage of GPU shader capacity. These metrics do not include all display, media-engine, WindowServer, and other service energy costs.

**This is an AC-powered resource comparison, not total app watts or a battery-discharge/runtime test.** Other applications, temperatures, and CPU/GPU frequencies were not controlled. The trial ranges are narrow enough to support the observed resource gap for this clip, but results need not generalize to other resolutions/codecs/displays. The rendering defaults are not guaranteed to produce pixel-identical images.

## Restoration and artifacts

VLC was closed. Player was reopened on its history screen using the current installed build. The original Efficient choice and 70% volume were preserved/restored. The existing temporary comparison history entry remains, with an updated resume position; the history still contains the same 17 entries.

- `results.json`, `summary.json`, six raw JSONL streams, and six metadata files preserve all accepted samples. No failed captures were omitted.
- `trial.py` validates visibility, activity, AC power, playback state, matching dimensions, and settings. `analyze.py` revalidates all checkpoints and calculates the averages.
- `launch_vlc.py` records the exact VLC launch options; per-run playback logs confirm its decoding/output path.
- `measure.m` is the CPU/GPU measurement helper, unchanged from the latest quality retest.
- Binary SHA-256 values are recorded in every trial's metadata. The Player executable is the installed build, not the newer smoke-harness-only build in `dist`.

No playback code changes were made for this comparison.
