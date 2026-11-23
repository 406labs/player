# Bundled libmpv installation and visible VLC comparison — November 23, 2026

## Installed change

Player now bundles a locally built, pinned mpv 0.42.0 with diagnostic OpenGL GPU timing queries **disabled by default**. `PLAYER_MPV_GPU_TIMERS=1` explicitly restores timing for profiling. This uses mpv's existing optional-timer fallback; it does not change scaling, decoding, draw submission, presentation or frame scheduling.

- `scripts/build-mpv.py` verifies the source archive SHA-256, applies `Support/mpv/optional-gpu-timers.patch`, and builds with pinned Meson 1.12.1 / Ninja 1.13.2 in an isolated Python environment. Cache inputs include source, patch, options, compiler/SDK, architecture, selected build environment and installed Homebrew formula versions. Cached library/header integrity is checked before reuse.
- `scripts/build-app.sh` builds against the pinned headers/library, rewrites the executable's load command to `@executable_path/../Frameworks/libmpv.2.dylib`, and signs the nested library before the app. The bundle includes upstream license/copyright files, the patch, and a build manifest with original and bundled library hashes.
- Homebrew's libmpv hash was checked unchanged. Codec dependencies still come from Homebrew: this is a pinned build recipe with recorded local dependencies, not a hermetic or standalone distribution. Existing OpenGL/Swift warnings remain; the local library targets this machine's SDK/runtime, so older-macOS compatibility is not established by this installation.
- Installed `/Applications/Player.app`; previous app retained at `/Applications/.player-update.vzm6khjd/Previous.app`. Staging and installed bundles passed strict/deep signature verification. The installed executable matches the validated dist executable.
- Installed executable SHA-256: `d2477866089dafc1dcc9394a9ae2b009e1eb0d80cdf464103d739e771d4de310`.
- Bundled libmpv SHA-256: `dc8faed2ff729ed03f4a6e11329d091cec26b5eaad18bdc32a3fd2dca67f7356`.
- Every Player measurement and the final reopened app were independently checked with `vmmap` to load the bundled library. Normal measured processes had neither the timer opt-in nor render-counter environment switches.

## Validation

**325 headless regression checks passed** using the standard smoke fixtures: renderer/default timing 27, renderer/diagnostic opt-in 27, fullscreen controls 51, PiP 122, visual subtitle synchronization 80, and seeking 18. The new renderer checks verify real GL draws and timer query behavior, rather than merely checking an environment string. Existing checks cover paused inactivity, exposure/resize/subtitle redraws, quality changes and Automatic power selection.

Separate observation runs verified actual VideoToolbox decoding, the six scaler options, and a 3024×1918 headless backing surface:

| Quality | Timing | Fresh frames/sec | Added renderer drops | Added decoder drops | Queries |
|---|---|---:|---:|---:|---:|
| Efficient | Diagnostic opt-in | 23.959 | 0 | 0 | 897 |
| Efficient | Default off | 24.000 | 0 | 0 | 0 |
| High Quality | Diagnostic opt-in | 23.950 | 0 | 0 | 1890 |
| High Quality | Default off | 23.972 | 0 | 0 | 0 |

These short counter windows follow ten seconds of settling; periodic statistics publication means their exact elapsed times differ slightly from the requested twelve seconds. All six comparisons of captured frames at seconds 35, 57 and 75—three in each quality mode—were **pixel-identical after decoding to RGBA** between timers enabled and disabled. Captures ran separately from resource measurements.

Two initial strict cadence attempts were not clean and are retained. The first diagnostic-enabled control failed the no-drop condition; its final total was six renderer drops, but its before/after pair was not retained, so that total cannot be described as six added drops. After adding saved counter pairs and longer settling, the enabled run passed, while a default-off run recorded one renderer drop across 301 new frames (23.90 fps), with no decoder drops. Substantial concurrent Vitest, find and OrbStack CPU load was then observed. Its contribution is plausible, not proven. The user explicitly chose **“Proceed under the current load.”**

`validate_quality.py` and its failed logs/counters retain the original strict assertions. `observe_quality.py` records the no-renderer-drop outcome explicitly under the authorized load, instead of silently relabeling a failure as passing; all four subsequent observation runs happened to have zero added drops. Do not claim uninterrupted zero-drop playback across every run or workload. These are pipeline counters, not independent physical display frame measurements.

## Fresh visible comparison

Means of three valid approximately 40-second runs per app, using the newly installed Player in **Efficient** mode and VLC 3.0.24:

| Metric | Installed Player | VLC |
|---|---:|---:|
| CPU, % of one core | **9.62%** | **9.04%** |
| CPU trial range | 7.63–10.64% | 8.26–9.46% |
| GPU execution / wall time | **2.97%** | **2.03%** |
| GPU trial range | 2.41–3.26% | 1.93–2.09% |

Player's means are **6.4% higher CPU** and **46.5% higher GPU execution time**. The CPU difference is only 0.58 percentage points of one core, smaller than run-to-run variation, and the ranges overlap. These results support “similar CPU usage in this loaded workload,” not a reliable claim that Player is faster or that a precise 6.4% CPU gap will repeat. GPU time was higher for Player across all observed ranges.

Earlier matched Efficient/VLC runs found a 29.7% CPU gap and 2.55× GPU time. The present result has a smaller observed gap, but different system load/frequency/temperature means that comparing those sessions is not a controlled estimate of the patch's isolated benefit. The prior same-library timing-on/off experiment remains the evidence for the approximately 10.3% CPU and 40.8% GPU reduction caused by the timing switch in its workload. Do not compound these percentages into a battery-life claim.

## Conditions and rejected run

- Order: Player 1 → VLC 1 → VLC 2 → Player 2 → Player 3 → interrupted VLC 3 → replacement VLC 3. The interrupted VLC run was onscreen/active for its first seven checkpoints, then offscreen/inactive at the last two. It is archived as `vlc-interrupted-3*` and excluded for invalid visibility, not its CPU/GPU result. All six accepted runs satisfy all 54 visibility, foreground, size, power and CPU-counter checkpoints; GPU counters are present and monotonic.
- Same local copied excerpt `/tmp/player-vlc-comparison/Playback comparison.mkv`: 720×404 H.264, 24000/1001 fps, AAC and English SubRip track, 180.846 seconds. No original media or encoding was changed. Both apps muted, native fullscreen on the same display at 1512×949 points / 3024×1898 backing pixels. Seek to 30 seconds, at least five seconds settling, then about 40.2 seconds sampling. GUI/tool latency introduces small scene-start differences for Player.
- Normal full apps, one playing at a time. No smoke/benchmark mode, forced drawing, diagnostic counters, screenshot capture, stack sampling, builds or our other tests during resource measurement. Player uses its regular UI and system integrations. Playback assertions remain active at every Player checkpoint.
- VLC uses hardware decoding, native fullscreen, first subtitle track, muted audio, title OSD off, fresh ignored config and local RC/logging as in prior comparisons. Logs confirm VideoToolbox H.264 and `caopengllayer` output. Every run starts with RC time 35, volume 0 and play state 3. VLC reports 967, 972 and 973 additional displayed frames respectively, **zero additional lost frames**. RC statistics span slightly more than the resource window. Normal Player does not expose a live frame-drop counter, so no zero-drop claim is made for its visible measurements.
- AC power throughout; the battery was at 80% with charging paused in preflight snapshots. Player's saved Automatic setting was temporarily overridden to Efficient to match the prior comparison. Automatic on AC normally selects High Quality; the visible table does **not** describe that quality mode.
- Heavy background work was explicitly allowed by the user and not stopped. Before/after top-process snapshots are retained with each run. Workload scheduling, clock frequency and thermal conditions were not controlled. This limits precision and comparison to quiet-machine sessions.
- CPU is process user+system ticks converted with the live Mach timebase. GPU is the measured PID's IORegistry accumulated GPU execution time divided by wall time, not shader utilization or watts. Display, WindowServer, external decode services and other processes are outside those process totals. Whole-device energy samples are retained but not attributed to Player. **No battery-discharge/runtime test or total per-app power measurement was performed.**

## Restoration and evidence

VLC was closed; the new installed Player was reopened on its history screen. Original **Automatic**, volume **70%**, and unmuted volume **70%** were restored and verified; Automatic was also checked in Settings. History still has 17 entries; the temporary clip's resume position advanced. Homebrew's libmpv remains unchanged. The running app uses the bundled library without requiring another restart.

`installation.json` contains the backup path, executable/library hashes and complete build manifest. `validation/smoke-results.json`, the initial failure logs/counters, observation results and both PNG sets retain validation evidence. `summary.json`, `results.json`, per-trial JSONL/metadata, loaded-image maps and VLC logs retain comparison evidence. `restoration.json` and `final-loaded-image.txt` verify the final state. Scripts reproduce the build/install/measure steps, with temporary clip/helper paths requiring recreation if removed.

The repo guide `docs/performance.md` and a new memory note record that this optimization is now installed, superseding the original experiment's “not installed” status. No commit or push was requested or performed.
