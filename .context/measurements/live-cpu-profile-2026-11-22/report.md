# Live playback CPU profile — November 22, 2026

## Finding

The largest remaining in-process CPU cost is the **main-thread video rendering path**. In the successful active capture, Player used **19.21% of one CPU core**. Its main thread consumed **10.98% of a core**, or **57.2% of Player's measured CPU time**.

The sampled path is `VideoView.draw → player_render → mpv_render_context_render → gl_video_render_frame → AppleMetalOpenGLRenderer / Metal / IOGPU`. mpv video rendering includes video passes, subtitle/OSD composition, IOSurface mapping, GPU timer queries and buffer presentation.

## Capture and validity

- Running installed Player PID 67731; binary SHA-256 `1564f32df7bf648381546b5a1ae46c1ff8ca08703a7d0b8ce8f1b0b30b2db1e3`.
- A successful 15-second native `sample` capture at a requested 2 ms interval, accompanied by 16.03 seconds of per-thread CPU counters at 1-second intervals. Playback was active at all 17 checkpoints. No playback controls, settings changes, app restart or source edits were made.
- The Mac was on battery power.
- Instruments/xctrace is unavailable in this Command Line Tools installation. This uses `/usr/bin/sample` plus libproc counters, without administrator access.
- An earlier capture became paused before stack sampling and was rejected. Only its first 16.01 seconds of uninterrupted playback are retained as a counters-only cross-check: Player used 16.12% of a core, with 58.7% of its CPU on the main thread. Different video/system conditions and profiling overhead can affect the total; the main-thread share agrees closely with the active profile's 57.2%.
- Per-thread counter deltas account for 99.62% of process CPU time. The small remainder includes transient threads and snapshot timing. Thread IDs, names, raw counter snapshots, sample stacks and the analysis script are archived here.

## CPU time by thread group

These are CPU-time counter deltas, not raw stack counts.

| Thread group | % of one CPU core | Share of Player CPU |
|---|---:|---:|
| Main thread, mostly rendering | 10.98% | 57.2% |
| mpv core playback thread | 2.29% | 11.9% |
| Four H.264 decoder submission workers | 0.88% | 4.6% |
| All remaining threads / residual | 5.06% | 26.3% |

Remaining threads include audio I/O, mpv video output and demux, CoreMedia callbacks, Metal/IOGPU completion workers, and short-lived work queues. The H.264 workers call VideoToolbox's remote decode interface; their thread names should not be interpreted as proof of CPU software decoding. VideoToolbox decode submissions and IOSurface-backed OpenGL texture mapping are directly visible in the stacks. No dominant full-frame CPU copy routine appears.

## Main-thread sampled paths

The main thread has 4069 stack samples. 3542 end in recognized wait/idle primitives; these are excluded from the following breakdown. Of the remaining 527 samples:

| Path | Non-wait samples | Fraction of non-wait main-thread samples |
|---|---:|---:|
| Video rendering | 397 | 75.3% |
| Other AppKit/run-loop work | 96 | 18.2% |
| SwiftUI/AttributeGraph | 16 | 3.0% |
| Playback sampling/model publication | 18 | 3.4% |

These fractions are **stack-sample proportions, not exact percentages of application CPU time**. Excluding known waits does not turn wall-clock stack sampling into a precise on-CPU profiler, particularly around graphics IPC and driver calls. The independent CPU counters establish that this thread really is the dominant CPU consumer.

Within rendering, a heuristic partition of non-wait samples gives:

| Path | Samples |
|---|---:|
| Other drawing | 223 |
| GPU timing queries | 36 |
| IOSurface mapping | 31 |
| Subtitle/OSD rendering | 98 |
| Buffer presentation | 9 |

The GPU timing path includes `timer_pool_stop → gl_timer_stop → glEndQuery_Exec → gldGetQueryInfo → GLDContextRec::flushContext`, with Metal command submission below it. Subtitle/OSD work includes both libass and graphics composition; it is distinct from the hidden SwiftUI transcript panel. Finder progress work appears mainly sleeping or waiting for its helper, so inclusive stack presence alone would overstate its CPU cost. mpv's builtin Lua threads are also mostly asleep.

## Next experiments suggested by this profile

1. Count requested updates, actual render calls and decoded/presented frames, then test coalescing callbacks and using mpv render-update flags to avoid redundant draws. The profile identifies rendering as a target; it does **not** yet prove duplicate rendering.
2. Measure the cost of render passes, subtitle/OSD composition and GPU timing queries on Apple's OpenGL-to-Metal implementation. Investigate whether diagnostic GPU timing can be disabled safely in the installed mpv version; this is a hypothesis to test, not a verified available switch or promised saving.
3. Consider a different rendering backend only if those focused experiments establish a meaningful benefit. Hardware decoding is already involved, so simply requesting it again is not the priority.

## API references

Per-thread time units and fields follow [Apple's XNU thread-info implementation](https://github.com/apple-oss-distributions/xnu/blob/main/osfmk/kern/thread.c). Stable thread IDs use `PROC_PIDLISTTHREADIDS` (28), and CPU counters use `PROC_PIDTHREADID64INFO`, as defined in [XNU's proc-info headers](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/sys/proc_info_private.h) and [dispatch implementation](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/kern/proc_info.c). CPU counter units were cross-checked against process rusage accounting. mpv's [OpenGL renderer source](https://github.com/mpv-player/mpv/blob/master/video/out/opengl/ra_gl.c) provides context for the observed rendering and timer symbols.
