# Live CPU and GPU measurement — November 22, 2026

Sampled the existing optimized Player process, PID 22222, over 60.18 seconds. All 12 intervals had an active video-playback sleep assertion at both endpoints. No playback control, app restart, builds, profiling or synthetic workloads ran during measurement.

| Metric | Mean | Attribution |
|---|---:|---|
| CPU | 19.90% of one core | Player process |
| Estimated CPU power | 23.58 mW | Player process |
| GPU execution-time percentage | 10.31% | Player's GPU clients |
| GPU energy-derived power | 152.15 mW | Entire GPU, all apps |
| GPU device utilization | 12.25% | Entire GPU, snapshot average |

Player's GPU figure is the sum of accumulatedGPUTime deltas across its IOAccelerator client AppUsage dictionaries, divided by elapsed time. It is execution-time activity, not a percentage of all possible shader throughput. Multiple queues can overlap in general; counters did not reset in this sample. User-client properties were queried individually via IORegistryEntryCreateCFProperty because ioreg's bulk dictionary did not expose them.

Whole-GPU watts come from the IOReport Energy Model channel named GPU Energy, explicitly labeled nJ, using IOReportCreateSamplesDelta. Other legacy channels in mJ returned zero and were not treated as evidence of zero consumption. This counter includes Player, WindowServer and all other GPU users. It cannot be assigned entirely to Player, nor reliably apportioned by execution-time percentage, since work and power differ by workload and frequency.

Player CPU power is the delta of proc_pid_rusage RUSAGE_INFO_V6 ri_energy_nj divided by elapsed seconds and 1e9; CPU ticks use the machine's 125/3 timebase.

No reliable app-total wattage is calculated. Adding the whole-GPU reading to Player's CPU power would include other apps' graphics while still missing display power, separate video-decoding services/media hardware, memory and other costs. The Mac remained AC-connected; this was not battery-discharge measurement. A controlled playing-versus-paused or closed-app system-power comparison would be needed to estimate incremental whole-system cost under matched conditions.

Method references: [macmon per-process GPU source](https://github.com/vladkens/macmon/blob/main/src/app/procs.rs) documents GPU user-client counters and units; [IOReport source](https://github.com/vladkens/macmon/blob/main/src/sources.rs) provides IOReport API declarations. The local Objective-C sampler is archived alongside raw samples and derived results. No monitoring package was installed and no administrator access was required.
