# Hidden-panel layout optimization — November 22, 2026

## Result

Across three trials per build with both subtitle panels previously opened and then closed:

| Metric | Baseline | Optimized | Change |
|---|---:|---:|---:|
| CPU, percentage of one core | 26.76% | 25.19% | 5.9% lower |
| Estimated CPU power | 89.84 mW | 41.02 mW | 54.3% lower |
| Interrupt wakeups/sec | 117.25 | 115.96 | approximately unchanged |

All three optimized CPU-power trial means (39.0–42.4 mW) were below all three baseline means (84.6–99.7 mW). One supplemental fresh-launch trial per version, with panels never opened, measured 94.0 versus 36.2 mW and CPU 25.93% versus 25.14%; this supplemental pair is not a repeated estimate.

## Change and checks

Collapsed panes no longer ask their children for layout sizes or place them. Pane content is created on first opening. After closing, the mounted view and its state remain, but parent-driven content rebuilding is skipped until reopening. Descendants retain their own observation. This does not eliminate every playback-driven update in the app.

154 headless checks passed: 12 focused horizontal/vertical pane checks, 51 fullscreen checks, 80 visual-sync checks, and 11 transcript checks. Tests verify lazy construction, absence of hidden measurement and parent rebuilding, native-view retention, fresh data on reopen, hidden windows, video aspect ratio, interrupted animations, scrolling, and timing behavior. The initial custom visual-sync fixture caused expected-track-count/aspect assertions to fail; the baseline reproduced the aspect failures. Repeating with the suite's standard 960×540 fixture and isolated subtitle files passed all checks without relaxing assertions.

## Method

Both release builds came from the same current workspace, including existing user edits. The same opt-in EnergyBenchmark workload was added before building the baseline. Only SubtitlePanePresentation.swift changed between baseline and optimized binary builds. Archived before/after source and binary hashes identify the variants.

The benchmark runs with --smoke-test --headless --energy-benchmark and --energy-reopened for the repeated workload. It loads a fresh copy of the same synthetic video per trial, opens both subtitle panels for two seconds, closes them, and waits three seconds before sampling four five-second intervals. Fresh media paths prevent resume records from changing the starting segment. Trial order: baseline, optimized, optimized, baseline, baseline, optimized; then one fresh-launch baseline and optimized trial. Both versions use the same hidden 30 Hz renderer. No builds or other playback tests ran during measurements. The user's normal Player and other apps remained running, so this is a matched diagnostic benchmark, not an isolated laboratory test.

Counters: proc_pid_rusage RUSAGE_INFO_V6. CPU time uses Mach ticks converted with 125/3; power is delta ri_energy_nj divided by elapsed seconds and 1e9. The counter measures estimated CPU energy, not GPU, display, separate decoder processes or total battery power. Therefore 54% lower CPU energy must not be described as 54% longer battery life or 54% less total app power. These results are not directly comparable with the earlier live-playback or short smoke-test measurements.

## Reproduction

Run scripts/test-pane-layout.sh for focused checks. The archived benchmark.py uses /tmp/player-layout-energy, Baseline.app and Optimized.app, a compiled usage.c helper, and fixture.mkv. Fixture generation used FFmpeg testsrc2 at 720×404 and 24000/1001 fps for 120 seconds, a sine audio track, libx264 ultrafast CRF 28, AAC audio and embedded SRT cues every two seconds. Read metadata.json and results.json for exact builds and per-interval measurements.
