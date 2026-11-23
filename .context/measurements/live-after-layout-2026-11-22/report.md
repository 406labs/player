# Live playback after layout optimization — November 22, 2026

Measured the user's restarted Player process without changing playback or the UI. PID 22222 loads /Applications/Player.app; its executable hash matches the optimized build in the layout benchmark. The open video remains the same H.264 720×404, 23.976 fps episode as the previous live check.

All 12 five-second intervals retained the same active Player video-playback sleep assertion at both ends. Total sampled playback: 60.14 seconds.

| Metric | Weighted mean |
|---|---:|
| CPU, percentage of one core | 19.82% |
| Estimated CPU power | 27.21 mW |
| Interrupt wakeups per second | 74.60 |
| Package-idle wakeups per second | 1.56 |

Five-second CPU readings ranged from 18.80% to 21.72%; CPU-power estimates ranged from 23.91 to 33.81 mW.

The earlier live check averaged 26.83% CPU and 140.66 mW over only 10.02 seconds of verified playback. The current readings are lower, but this is an observational comparison: playback segment, UI state, other applications, scheduling and sampling duration were not held fixed. Use the separate matched layout benchmark for stronger evidence of the change's effect.

The Mac is connected to AC power, so this does not measure battery discharge. CPU watts derive from proc_pid_rusage RUSAGE_INFO_V6 energy deltas and exclude GPU, display and separate decoding services. CPU ticks were converted with the machine's measured 125/3 Mach timebase. No source changes, builds, synthetic playback tests, profiling or UI automation were run during this sample.
