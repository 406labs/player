# Live Player energy check — November 22, 2026

The previous timer optimizations are present in the running build. No VLC comparison was performed: VLC was not found, and the user clarified that their comparison was based on previous experience.

## Measurements

Observed the existing process (PID 31999) for about 90 seconds without changing its playback. Playback was paused and resumed during that period. The initial 60-second series has mixed states and must not be averaged as sustained playback. A second 30-second series records the display-sleep assertion before and after each interval; only unchanged, present assertions count as confirmed playback. This yielded 10.0 seconds of confirmed playing intervals, 15.0 seconds without an assertion, and one transition interval excluded from both groups.

| Metric | Confirmed playback | No playback assertion |
|---|---:|---:|
| CPU (% of one core) | 26.83% | 0.62% |
| Estimated CPU power | 0.1407 W | 0.0016 W |
| Interrupt wakeups/s | 79.8 | 16.6 |

Video: H.264 High, 720×404, 23.976 fps. The five-second stack profile contains VideoToolbox decoding calls, SwiftUI view updates/layout, subtitle-panel layout and OpenGL rendering. This is evidence for investigating UI/layout overhead, not a quantified attribution of total energy. Current source keeps subtitle/clip panes mounted and measures their content even when their reveal progress is zero, while ContentView observes the full PlayerModel including playback position.

Running image UUID D8917E0F-6105-3289-BF20-20D4F1645202 matches the installed executable. SHA-256: 74ffc8c1ba6793aa10c8e85d41b29f44b28f775abee9c0b2cbe36d07bf3e8d6c. MPVEventWakeup symbols are present. This is a newer build than yesterday's comparison.

The Mac was on AC power, charging at 69% at the start. These figures cannot determine battery discharge per hour. CPU power uses proc_pid_rusage RUSAGE_INFO_V6 energy deltas; it excludes GPU, display, decoding services in other processes and other whole-system costs. CPU-time conversion uses the same machine's measured Mach timebase of 125/3. Windows, pointer, playback and source files were left unchanged. No comparison with yesterday's synthetic headless power numbers should be treated as a regression measurement.

Next useful investigation: measure the cost of SwiftUI progress updates and hidden-pane layout in a controlled comparison. A fair VLC comparison still requires both players using the same video, playback segment, output size, subtitles, brightness and power conditions.
