# Actual playback after transcript and state-cache changes — November 22, 2026

Measured restarted Player PID 67731 for 60.19 seconds, in twelve 5-second intervals. Playback was active at all 13 checkpoints, identified by Player's video-playback sleep assertion. CPU and GPU counters remained available and nondecreasing. The installed binary matches the tested optimization build: `1564f32df7bf648381546b5a1ae46c1ff8ca08703a7d0b8ce8f1b0b30b2db1e3`.

The Mac was on **battery power**, showing 80% at both the beginning and end. The previous live sample was on **AC power**. No playback controls, window changes, builds, synthetic workloads or UI automation were performed during the sample.

| Metric | Previous live sample (AC) | Current sample (battery) | Attribution |
|---|---:|---:|---|
| CPU usage | 19.01% | 20.24% | Player; percent of one core |
| Estimated CPU power | 19.61 mW | 17.59 mW | Player CPU only |
| GPU execution time / wall time | 6.39% | 6.43% | Player GPU clients |
| Whole-GPU power | 493.17 mW | 516.50 mW | All apps and system graphics |
| GPU device utilization | 55.67% | 55.92% | Whole-device snapshot average |

Player CPU ranged from 18.52% to 21.65% across intervals. Its GPU execution percentage ranged from 5.74% to 7.30%.

## Interpretation

This live sample does not show lower Player CPU usage: CPU was about 6.5% higher, GPU activity was effectively unchanged, and the CPU energy estimate was about 10.3% lower. Power source, video segment and system activity were not held constant. These differences cannot be attributed solely to the code changes, and the lower CPU energy estimate does not establish total battery savings.

Other graphics work was present: the same process execution counters measured Codex helper PID 11880 at 21.30%, WindowServer at 9.97%, and Player at 6.43%. Execution-time percentages are not measures of total shader throughput and cannot be used to apportion GPU watts. Whole-GPU power of 0.516 W must not be assigned entirely to Player or added to its CPU estimate as an app-total wattage.

## Method

CPU time and kernel energy estimates use proc_pid_rusage RUSAGE_INFO_V6; Mach timebase was queried as 125/3. Per-process GPU execution time sums IOAccelerator user-client AppUsage.accumulatedGPUTime deltas. Whole-GPU power uses the IOReport GPU Energy channel labeled nJ; legacy zero-valued mJ channels are ignored. GPU device utilization is a separate sampled counter.

Counters exclude or separately attribute some memory, media-engine, display and service costs. A 60-second sample with unchanged displayed battery percentage cannot establish battery-discharge rate. Raw counters, derived intervals and sampler source are archived alongside this report.
