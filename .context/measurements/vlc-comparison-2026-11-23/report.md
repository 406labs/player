# Player versus VLC — November 23, 2026

## Finding

VLC used less CPU and per-process GPU execution time in this matched fullscreen playback test. Player averaged **16.39% of one CPU core**, versus **9.97%** for VLC: **64.3% more CPU**. Player GPU execution time averaged **9.52% of wall time**, versus **2.16%**, approximately **4.41×** VLC. These are resource-usage measurements, not battery percentage or app-total watts.

## Visible playback: three runs per app

| Metric | Player | VLC |
|---|---:|---:|
| CPU mean | 16.39% | 9.97% |
| CPU trial range | 16.08–16.87% | 9.62–10.25% |
| GPU execution-time mean | 9.52% | 2.16% |
| GPU trial range | 9.48–9.56% | 2.14–2.18% |

Three approximately 40-second captures per application, in alternating Player/VLC pairs. Each capture follows a seek to 30 seconds and approximately five seconds of settling, sampling roughly the same 35–75-second portion of the excerpt. Both apps were fullscreen, muted, and displayed the same 1512×949-point area (3024×1898 backing pixels) on the same display. Other playback instances were closed between visible runs. Both applications were active and their fullscreen video windows were on screen at every one of the nine checkpoints in every accepted visible capture. Player was playing at all checkpoints; VLC advanced from roughly 34/35 to 75 seconds and reported 966–973 displayed frames and zero additional lost frames per capture. Its statistics queries bracket a slightly longer interval than the CPU/GPU sampler.

## Playback on another desktop: two runs per app

At the user’s request, separate background captures were made while the user worked on the main desktop. Both video windows remained on their own fullscreen desktops, with neither app hidden or minimized. The measured video window was off screen and its application inactive at every checkpoint. Only one player was playing at a time; the other was paused. These captures took place between the first and second visible pairs.

| Metric | Player | VLC |
|---|---:|---:|
| CPU mean | 9.88% | 7.06% |
| GPU execution-time mean | 6.34% | 0.00% |

VLC’s accumulated per-process GPU-time counter was unchanged throughout both background captures. This was not paused playback: media time advanced from 34/35 to 75 seconds, and VLC reported 974 and 969 additional displayed frames with zero additional lost frames. The displayed-frame statistic is a video-output pipeline count, not proof of physical presentation on a screen. Hardware decoding and audio can still consume power even when this GPU counter is flat. Player remained playing while its GPU counter continued increasing.

The clearest next optimization is to avoid GPU rendering while Player’s video is fully occluded or on another desktop, while maintaining audio and playback timing and redrawing promptly when visible again. This comparison supports investigating that path; it does not implement or measure such a fix.

## Workload and fairness limits

- Both installed applications were measured through their normal visible UI. Player was not in smoke-test/headless mode and no forced-draw timer or render diagnostic wrappers were active.
- Player executable SHA-256: `fa2b2216d936669897f99e4ac01ec860a20520f04d176ed2c95b98401a12d4e9`.
- VLC 3.0.24 executable SHA-256: `26a122e5b2e3b3ac31634cbfd671d7c9c4648ba0618931e75424289a9c9b42b2`.
- The same local 180.846-second excerpt was copied without re-encoding from an episode in Player’s recent history: 720×404 H.264, 23.976 fps, AAC audio and one English SubRip track. The original media file was not modified. The local temporary excerpt is `/tmp/player-vlc-comparison/clip.mkv`; its hash is recorded in `summary.json`.
- VLC used a fresh configuration (`--ignore-config`) with hardware decoding enabled, muted audio, the first subtitle track, native fullscreen, title OSD disabled, local RC diagnostics and diagnostic logging. Recent-items recording, media-key interception, controlling other music players and metadata network access were disabled for the comparison. The startup log confirms VideoToolbox H.264 decode and the `caopengllayer` output module.
- Player used its installed settings and full normal integrations. Its configured mpv hardware decode mode is `auto-safe`; prior live profiling confirmed VideoToolbox use, but its decoder was not independently queried during these captures. Player does not expose live dropped-frame counters in this ordinary launch mode, so no zero-dropped-frame claim is made for Player here.
- Input, frame rate and fullscreen size were matched. The apps retain their own scaling, color, subtitle and rendering defaults; this is not an equal-filter-quality experiment and does not isolate the cause of the visible rendering difference.
- All accepted captures were on AC power with the battery charging. Brightness was not changed. These are not battery-discharge measurements. User/system work during the background runs was not controlled; those runs must not be mixed with the visible averages.
- Fullscreen visibility and active-app state were checked through read-only window-server metadata at every sample. Preliminary captures with paused playback, uncertain visibility, or windows on another desktop were excluded from the visible comparison. Rejected/preflight records are retained separately for audit. The corrected RC handling explicitly resumes paused VLC before seeking; `is_playing` alone was found insufficient to distinguish its paused state.
- Player’s original unmuted volume was restored (70%), and both test applications were closed at the end. The temporary comparison file and its test history entry remain local for reproducibility.

## Counter definitions

CPU uses `proc_pid_rusage(RUSAGE_INFO_V6)` elapsed process CPU ticks and the queried Mach timebase (125/3 ns per tick); 100% means one CPU core. Per-process GPU usage sums IOAccelerator `AppUsage.accumulatedGPUTime` deltas divided by elapsed wall time. GPU percentage is execution time, not fraction of all shader throughput. Samples are approximately five seconds apart; each trial average is weighted by actual elapsed time.

Raw records also include kernel CPU-energy estimates, whole-device GPU utilization and IOReport GPU Energy. These do not establish total Player/VLC watts: media engines, display, services and memory costs are not fully attributed, and whole-GPU energy includes other applications. User activity substantially changed whole-device GPU power during the background phase, so those values are not used to claim app-specific battery savings.

`results.json` contains the accepted visible trial metrics and validity checks; `background/results.json` contains the separately analyzed off-screen trials. Raw JSONL counter streams, VLC time/frame statistics, sampler source, analysis scripts and launch arguments are archived here. No Player playback code was changed for this comparison.
