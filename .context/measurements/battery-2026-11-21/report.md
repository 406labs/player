# Player energy comparison — 2026-11-21

Fewer interrupt wakeups were measured. These measurements do not establish a battery-life improvement.

| Metric | Previous build | Optimized build |
|---|---:|---:|
| Playing: interrupt wakeups/s | 136.0 | 118.3 |
| Playing: CPU (% of one core) | 17.6% | 18.8% |
| Playing: estimated CPU power | 103.4 mW | 118.4 mW |
| Paused: interrupt wakeups/s | 67.9 | 52.5 |
| Paused: CPU (% of one core) | 5.8% | 5.6% |
| Paused: estimated CPU power | 6.7 mW | 6.4 mW |

## Method and limits

Six sequential trials in old/new/new/old/old/new order, three per build, using the same synthetic 960×540, 24 fps H.264/AAC fixture. Both builds ran the existing hidden smoke test with --stay-open. Each trial sampled playback for 2.5 seconds after a one-second startup delay, then sampled the paused process for ten seconds after the smoke sequence finished and two more seconds settled. Playback/render/pause/seek assertions passed in all six trials.

Read proc_pid_rusage RUSAGE_INFO_V6 counters. CPU time uses Mach ticks, converted with the measured 125/3 timebase. CPU watts are the change in ri_energy_nj divided by elapsed seconds and 1e9. The original temporary logs labeled raw Mach ticks cpu_ns; the archived JSON corrects that label.

Playing CPU-energy samples ranged from 87.8–121.6 mW for the previous build and 84.2–162.4 mW for the optimized build.

This is a small diagnostic comparison, not a sustained battery benchmark. Playing samples are short and near startup. The smoke harness forces hidden rendering at 30 Hz even while paused, and does not instantiate the normal fullscreen controller, so it cannot measure the fullscreen-polling change. CPU energy excludes GPU, display and whole-system power. The user’s existing Player process and other apps remained running. Previous-installed versus current-installed binaries were compared; existing unrelated workspace changes were included in the current build, so this is not a source-isolated experiment. Full powermetrics sampling was unavailable without administrator access. Battery snapshots during trials reflect the entire Mac and the benchmark load; they cannot be attributed to Player.

## Counter sources

[Apple XNU process resource accounting](https://github.com/apple-oss-distributions/xnu/blob/main/osfmk/kern/bsd_kern.c) maps the process energy counter to task energy. [Apple XNU recount definitions](https://github.com/apple-oss-distributions/xnu/blob/main/osfmk/kern/recount.h) specify CPU energy in nanojoules and time in Mach units.

Raw measurements, summary, binary hashes, and the local measurement script are alongside this report. No app source was changed during measurement.
