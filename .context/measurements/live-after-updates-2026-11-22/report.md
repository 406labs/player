# Actual playback CPU and GPU — November 22, 2026

Measured restarted Player PID 50166 for 60.17 seconds, using twelve 5-second intervals. The installed binary matches the four-optimization build: `772877ff59e32380f7dcab7e7030763d31cbe4ae05ed48fddad6546b9570f4e3`. The first attempted measurement found Player idle and was discarded. After the user started playback, a fresh sample had an active Player video-playback sleep assertion at all 13 checkpoints. No playback controls, app restarts, builds, synthetic workloads or UI automation were performed during the retained sample. The Mac was on AC power, battery 80%, not charging.

| Metric | Previous live sample | Current live sample | Attribution |
|---|---:|---:|---|
| CPU | 19.90% | 19.01% | Player; percentage of one CPU core |
| Estimated CPU power | 23.58 mW | 19.61 mW | Player CPU only |
| GPU execution time / wall time | 10.31% | 6.39% | Player GPU clients |
| GPU power | 152.15 mW | 493.17 mW | Entire GPU, all applications |
| GPU device utilization | 12.25% | 55.67% | Entire GPU; snapshot average |

Player CPU ranged 16.92–20.68% across intervals. Player GPU execution ranged 5.28–7.36%.

## Interpretation

The current sample has about 4.5% lower Player CPU and 38.0% lower Player GPU execution time than the earlier live sample. This is an observational comparison: video segment, window configuration and system activity were not held constant, so these percentages cannot be attributed solely to the changes.

Whole-device GPU load was higher than in the previous sample. The same accumulated GPU counters show Codex helper PID 11880 at 24.94% execution time/wall time, Player at 6.39%, and WindowServer at 4.90%. These counters are not additive measures of shader utilization, and do not allocate GPU watts. They demonstrate concurrent graphics work outside Player. Do not assign the entire GPU's 0.493 W to Player or add it to Player CPU power as an app-total estimate.

## Method

CPU time and estimated energy use `proc_pid_rusage(RUSAGE_INFO_V6)`, with the machine's queried Mach timebase of 125/3. GPU execution time sums each PID's IOAccelerator user-client `AppUsage.accumulatedGPUTime` deltas; all sampled counters remained available and nondecreasing. Whole-GPU power uses the IOReport `GPU Energy` channel explicitly labeled nJ. The old mJ channels returning zero are ignored. GPU device utilization is a separate IOAccelerator snapshot metric.

The CPU estimate and GPU activity counters do not include all memory, display, media hardware or separately attributed service costs. This is not a battery-discharge test and does not establish total app watts. Raw samples, derived intervals and the sampler source are retained beside this report.
