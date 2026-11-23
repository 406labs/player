# Actual playback after render callback changes — November 22, 2026

Measured the user's restarted, installed Player (PID 6760) for 60.18 seconds in twelve approximately 5-second intervals. Player's video-playback sleep assertion was active at all 13 checkpoints. CPU and GPU counters were available and nondecreasing throughout. The process started after installation and the installed executable matches the verified build: `fa2b2216d936669897f99e4ac01ec860a20520f04d176ed2c95b98401a12d4e9`.

Both this capture and the preceding live capture were on battery power. The battery display remained at 68% during this capture. No playback controls, window changes, builds, synthetic playback workloads or UI automation were performed during measurement. This is the real running app, with no hidden-test drawing driver or render diagnostic wrappers.

| Metric | Previous live sample | Current live sample | Attribution |
|---|---:|---:|---|
| CPU usage | 20.24% | 17.39% | Player; percentage of one CPU core |
| GPU execution time / wall time | 6.43% | 8.40% | Player GPU clients |
| Estimated CPU power | 17.59 mW | 50.72 mW | Player CPU only |
| Whole-GPU power | 0.516 W | 0.271 W | All apps and system graphics |
| GPU device utilization | 55.92% | 27.83% | Whole-device sampled counter |

Player CPU ranged from 14.58% to 28.14% across the 5-second intervals; Player GPU execution-time percentage ranged from 5.56% to 10.68%.

## Interpretation

Relative to the previous live sample, CPU changed by -14.1% and Player GPU activity by +30.6%. This is not a controlled before/after experiment: video segment, playback/window conditions, thermal state and other system activity were not held fixed. The changes cannot be attributed solely to the rendering patch. The matched hidden benchmark found no demonstrated steady-playback improvement beyond run-to-run noise.

GPU execution-time percentage is not total shader utilization or watts. Whole-GPU power includes other applications and must not be assigned wholly to Player or added to its CPU energy estimate as total app power. Counters do not fully attribute display, media-engine, memory and service costs. Unchanged battery percentage over one minute does not establish battery-discharge rate.

## Method and artifacts

CPU: proc_pid_rusage RUSAGE_INFO_V6, with the queried Mach timebase 125/3 ns/tick. Per-process GPU: IOAccelerator AppUsage.accumulatedGPUTime deltas. Whole-GPU power: IOReport GPU Energy, using the nJ channel only. Aggregate CPU/GPU usage is time-weighted over the capture. The sampler source, raw counter stream, derived intervals and summary are archived in this directory.
