# Playback performance and battery findings

Last updated: November 23, 2026. Read this before proposing or measuring playback power optimizations. Results describe this Mac and the workloads below; verify the running build and settings before reusing them.

## Current state and decisions

- Playback already uses VideoToolbox for the tested H.264 clip. Decoder worker names alone do not mean software decoding. The render path remains libmpv OpenGL through `NSOpenGLView` and Apple's OpenGL-to-Metal driver.
- Efficient is the default rendering choice. It uses bilinear luma/chroma/downscaling and disables sigmoid upscaling and corrected/linear downscaling. High Quality restores Lanczos, inherited chroma scaling, Hermite downscaling and the previous processing options. Automatic selects High Quality on AC and Efficient on battery through power-source notifications, without a polling timer. The user's saved choice at the end of this investigation is **Automatic**; do not silently replace it with Efficient for ordinary use.
- The user compared original captured frames and found the Efficient difference mainly when zooming deeply. Keep the quality choice configurable. The user is not interested in prioritizing offscreen/other-Desktop playback savings because they normally pause when not watching.
- GPU timing suppression is now **bundled and installed in Player**. `scripts/build-mpv.py` builds pinned mpv 0.42.0 with `Support/mpv/optional-gpu-timers.patch`; `scripts/build-app.sh` packages/signs it and records build inputs and hashes. Normal playback disables diagnostic timing queries; `PLAYER_MPV_GPU_TIMERS=1` explicitly restores them for profiling. Homebrew's copy is untouched. Transitive codecs still depend on Homebrew, so this is not a standalone distribution. See [build notes](../Support/mpv/README.md) and the [installation/validation report](../.context/measurements/bundled-mpv-2026-11-23/report.md).

## Results worth carrying forward

CPU is percent of one CPU core. GPU is per-process GPU execution time divided by elapsed wall time, **not** shader capacity, total GPU utilization, watts, or battery drain.

| Experiment | CPU | GPU execution / wall time | Interpretation |
|---|---:|---:|---|
| Latest lighter-load Player Efficient vs VLC, 3 valid visible runs each | 10.31% vs 9.14% | 3.09% vs 2.08% | Player used 12.8% more CPU and 48.7% more GPU time; observed ranges separated. Not total power. |
| Installed bundled Player Efficient vs VLC, 3 valid runs each under background load | 9.62% vs 9.04% | 2.97% vs 2.03% | CPU means differ by 6.4% but ranges overlap; GPU time is 46.5% higher. Loaded-system result, not a quiet baseline. |
| Visible Player Efficient vs VLC, 3 runs each | 12.04% vs 9.29% | 5.32% vs 2.08% | Player used 29.7% more CPU and 2.55× GPU time in that comparison. |
| GPU timers enabled vs disabled, same experimental library, 3 runs each | 11.15% → 10.01% | 5.27% → 3.12% | 10.3% less CPU and 40.8% less GPU time; all disabled ranges below enabled ranges. |
| Efficient vs High Quality, corrected headless workload, 3 runs each | 6.97% vs 9.50% | 4.17% vs 6.85% | Efficient used 26.6% less CPU and 39.1% less GPU time. Absolute numbers are not comparable to visible playback. |

The visible workload is a 720×404 H.264/AAC excerpt at 23.976 fps with an English SubRip track, muted, native fullscreen at 1512×949 points / 3024×1898 backing pixels, on AC. Each accepted visible run lasts about 40 seconds after seeking to 30 seconds and settling. The lighter-load comparison is the latest matched VLC test. Its process CPU/GPU ranges separated; the preceding installed-bundle run was under explicitly authorized heavier load. The earlier offscreen VLC run was excluded and retained with that evidence. **Do not mix results from separate sessions into a new matched comparison**, or multiply separate experiments' improvements into a cumulative battery saving.

Evidence:

- [Latest lighter-load visible comparison and restoration](../.context/measurements/vlc-lighter-load-2026-11-23/report.md)
- [Installed bundle, regression checks and fresh VLC comparison](../.context/measurements/bundled-mpv-2026-11-23/report.md)
- [GPU timing experiment, profile, validation and patch](../.context/measurements/gpu-timing-2026-11-23/report.md)
- [Visible Efficient vs VLC](../.context/measurements/vlc-efficient-visible-2026-11-23/report.md)
- [Quality-mode retest](../.context/measurements/quality-retest-2026-11-23/report.md)
- [Scaling investigation and frame captures](../.context/measurements/scaling-2026-11-23/report.md)

## Work already done and measurement corrections

1. Hidden subtitle panes are built lazily and skip collapsed layout/parent rebuilding while retaining native views and state. See [layout findings](../.context/measurements/layout-2026-11-22/report.md).
2. `PlaybackProgress` isolates the clock from broad model observation; hidden controls unsubscribe without replacing native views. Now Playing updates are event-driven. Paused/unloaded sampling stops after settling. Fullscreen auto-hide uses events and one deadline. See [playback updates](../.context/measurements/playback-updates-2026-11-22/README.md).
3. Hidden transcript tracking stops; visible focus uses indexed cue lookup. Typed mpv property observations cache pause/seeking/EOF/duration. Ordinary sampling queries position only. Functional work was eliminated, but repeated measurements did **not** establish a consistent whole-app saving. See [transcript/state findings](../.context/measurements/transcript-state-2026-11-22/report.md).
4. Render callbacks coalesce onto the main run loop and use `MPV_RENDER_UPDATE_FRAME`. Normal exposure/resize/PiP redraws remain valid. Corrected steady playback already draws once per video frame; callback changes did **not** demonstrate a steady CPU/GPU gain. See [duplicate-draw investigation](../.context/measurements/render-2026-11-22/report.md).
5. **The old headless benchmark's forced 30 Hz draw timer duplicated AppKit layer drawing.** Its absolute numbers are superseded by the corrected harness. Removing that timer was a benchmark correction, not a production speedup. Earlier measurements of the user's actual visible app did not use that driver and are unaffected. Never directly compare old and corrected harness totals.

Keep AppKit exposure redraws independent of new-frame gating. Do not draw directly from mpv callbacks in addition to normal layer drawing. Do not enable mpv advanced control casually: the current main-thread synchronous API usage needs a deadlock review first. Do not hide required GL symbols to suppress timers.

## GPU timing mechanism and remaining work

mpv 0.42.0 creates OpenGL elapsed-time queries for render diagnostics. Live stacks show `gl_timer_stop → glEndQuery → graphics-driver submission`. The original experiment patched only `gl_timer_create`: an explicit test switch returned `NULL`, using mpv's supported optional-timer fallback. The installed patch now uses that fallback by default, with a diagnostic opt-in. Drawing, presentation, frame scheduling, decoding and scaling options are unchanged. Timer statistics become unavailable by default; that is the diagnostic tradeoff.

The isolated build passed 25 headless rendering checks with subtitle media. Independent cadence checks found about 24 fps, zero added renderer/decoder drops, and queries changing from three per new frame to zero. Three captured scaled frames were pixel-identical after PNG decoding. These checks do not prove physical presentation has no dropped frames across every codec, display or HDR mode.

The installed integration subsequently passed 325 headless checks and six pixel comparisons across both quality modes. Two initial cadence attempts failed the strict zero-renderer-drop condition while heavy background work was present; they are retained, and load was not proven to be the cause. After the user authorized continuing under load, four further observation runs held about 24 fps with zero added renderer/decoder drops. Preserve both the failures and successful follow-ups when summarizing validation.

The fresh Efficient CPU profile puts about half of the pre-bundling app's CPU on the main thread. After suppressing timers, the sampled query path disappears; drawing and buffer presentation remain prominent. Profile sample proportions are not precise on-CPU attribution. A `CAOpenGLLayer` presentation prototype, as used by VLC, is a possible next experiment, **not** proof of a redundant copy or duplicate flush in Player. The latest lighter-load run also found higher WindowServer CPU snapshots with Player (44.5–48.5% versus 18.2–21.9%); measure interval compositor counters before attributing this difference or adding it to app totals. Broader codec/display/HDR coverage remains useful; the integration has validated both quality modes, seeking, subtitles, resizing, fullscreen controls and PiP.

## Rules for future measurements

- Routine smoke tests must explicitly pass `--headless`. Visible benchmarking needs the user's desktop availability; stop desktop interactions when they request control. Preserve and restore preferences, volume and app state.
- Match clip, segment, subtitles, audio/mute, display/backing dimensions, quality policy, foreground/fullscreen state, power source and build. Use repeated runs with reversed ordering. Keep builds, captures, stack sampling and other tests out of resource-measurement windows.
- Verify the actual running executable **and loaded libmpv path**, not just the app bundle on disk. A restarted app can differ from an old still-running process. Save hashes, environment switches and raw counters.
- Require active playback and visibility at every checkpoint. Reject mixed paused/playing intervals, changed power source or another playing Player process. VLC `is_playing` may return 1 while paused; use status, advancing time and frame statistics instead.
- CPU counters use `proc_pid_rusage(RUSAGE_INFO_V6)` and the live Mach timebase. Do not hard-code nanoseconds; this machine reports 125/3 ns per tick. GPU counters sum the measured PID's `AppUsage.accumulatedGPUTime` in IORegistry. Validate counters and monotonic deltas.
- A hidden 1512×949-point content window has measured 3024×1918 backing pixels, whereas native visible fullscreen measured 3024×1898. Record actual dimensions; do not assume they match.
- Headless mode suppresses system Now Playing/Finder integration. Keep its measurements distinct from normal visible apps. Captures add forced drawing/readback; collect them separately.
- Kernel CPU energy estimates exclude GPU, display and separate services. Whole-device IOReport energy includes unrelated applications. Neither is total per-app power. Activity Monitor's historical energy ranking is not a matched playback benchmark. No controlled battery-discharge/runtime experiment has been completed here; resource reductions must not be described as equivalent battery-life gains.

Reports and raw results are under `.context/measurements/`. Keep this document linked from README and update it when an experiment becomes an installed feature or a later result supersedes an earlier conclusion.
