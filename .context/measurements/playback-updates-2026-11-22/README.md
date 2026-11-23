# Playback update power optimizations — 2026-11-22

## Changes

1. Split the fast playback clock into `PlaybackProgress`. Only time-dependent controls observe it, and hidden controls unsubscribe without recreating their native views.
2. Refresh Now Playing metadata on media, playback-state, duration, track, queue and seek/frame-step events, instead of every position tick.
3. Stop the playback sampling timer when unloaded or paused and settled. Observe libmpv state transitions to restart sampling; keep temporary sampling for seek/frame-step completion. Save settled paused seeks once and avoid repeated unchanged paused saves.
4. Replace fullscreen's repeating polling timer with pointer/window/app/model events and a single pending auto-hide deadline.

## Method

- Release builds of the same workspace: baseline includes the previous hidden-subtitle-pane optimization. The source snapshot was taken before these four changes, after adding identical benchmark mode support to both builds.
- Same 120-second H.264/AAC fixture with embedded subtitles, window size, renderer and build settings. Each trial uses a fresh media path. Both subtitle panels are opened and closed before sampling.
- Hidden (`--smoke-test --headless`) windows; muted playback. No activation, physical pointer movement, or changes to the user's running Player session.
- For each mode: Baseline → Optimized → Optimized → Baseline, 20 seconds per run after warmup. Four 5-second intervals per run; 40 sampled seconds per version/mode.
- Windowed/fullscreen use the same synthetic 30 Hz headless OpenGL redraw driver. Fullscreen is simulated with fullscreen model/control state and no cursor actions. Paused mode stops the synthetic driver in both builds.
- CPU time and kernel CPU energy estimates: `proc_pid_rusage` (`RUSAGE_INFO_V6`), with this machine's 125/3 Mach timebase. CPU percentage is relative to one CPU core. CPU mW is an estimate, not an external power measurement.
- GPU execution time: each measured PID's `IOAccelerator` user-client `AppUsage.accumulatedGPUTime`, summed and divided by elapsed wall time. This is GPU execution-time/wall-time percentage, not watts or whole-device utilization.

## Limits

These controlled trials measure the combined effect of all four changes, not each change separately. Short-run energy estimates vary with scheduling and background activity. Headless rendering differs from visible native fullscreen playback. The smoke harness suppresses system Now Playing publication and Finder metadata writes, so their macOS IPC/service-side savings are not included. Per-process counters exclude display power and work attributed to other processes/services; results do not establish total application watts or battery-life improvement. GPU rendering/decoding has not been changed.

## Validation

- 124 unit tests passed.
- Final release build: 402 headless checks passed: power behavior 18, picture-in-picture 122, clip export 40, episodes 24, seeks 18, fullscreen controls 51, media keys 38, visual subtitle sync 80, transcript 11.
- An earlier candidate also passed completion 8 and sleep 11 checks; these are included in `checks.json`.
- Power checks cover clock isolation, native view identity after hide/show, hidden-control subscription suspension, paused inactivity for 16 seconds, no repeated paused saves, engine-driven pause/resume, Now Playing event updates, seek/frame-step completion, and unloading.
- Release build, strict code-signature verification, and `git diff --check` passed.
- Test fixture setup was corrected for episodes and clip export before the final runs. Initial PiP native-view replacement was fixed by retaining a stable content subtree while toggling the clock subscription.

Binary hashes and ordering are in `manifest.json`; `implementation.patch` records the changes against the pre-change source snapshot. Measurement scripts and raw counter samples are retained alongside this report.

## Measured results

Means of two 20-second runs per build/mode.

| Mode | CPU % before → after | CPU change | CPU estimate mW before → after | GPU execution % before → after |
|---|---:|---:|---:|---:|
| windowed | 25.470 → 25.041 | -1.7% | 46.222 → 31.826 | 12.561 → 12.833 |
| fullscreen | 26.183 → 23.995 | -8.4% | 48.514 → 24.722 | 12.896 → 12.433 |
| paused | 0.246 → 0.090 | -63.4% | 0.151 → 0.055 | 0.000 → 0.000 |

Windowed CPU improvement is small relative to run-to-run variation (optimized trials 24.39% and 25.70%, baseline 25.44% and 25.50%). Fullscreen CPU improved consistently in both optimized runs (24.07% and 23.92%, baseline 26.43% and 25.93%). Paused CPU fell consistently from about 0.25% to 0.09% of one core; the absolute saving is small. GPU execution remained around 12–13% during playback and zero while paused, with no convincing GPU improvement established.

CPU energy estimates fell about 31% windowed and 49% fullscreen. These are CPU-only kernel estimates in a short controlled workload, not total app power or battery-life percentages.
