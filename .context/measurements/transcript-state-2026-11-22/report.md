# Hidden transcript tracking and cached playback state — November 22, 2026

## Implementation

- Hidden transcript panels no longer track each position change. Opening the panel synchronously refreshes highlighting from the latest position, subtitle track and timing edits. Rendered video subtitles remain managed by mpv.
- Visible transcript focus uses a sorted index of adjusted cue start times and binary search. Coincident starts, gaps, backward seeks and shifts that reorder cue times retain the previous focus semantics. The index is invalidated when cues or synchronization change and rebuilt when needed.
- mpv now observes typed pause, seeking, EOF and duration property values and copies their payloads into a playback-state cache. The cache is seeded once for each loaded file. The regular sampler queries only position, and the intro/outro auto-skip path also uses cached seeking state.
- Successful pause/seek commands update the relevant cached state immediately. Playback restart resolves fast seeks whose intermediate seeking=true value may be coalesced by mpv. Property events are drained together before notifying the model.
- Direct queries on explicit user actions and clip-preview behavior are retained. No renderer or decoding settings changed.

## Validation

New core tests compare indexed results with the previous lookup for gaps, reverse seeks, duplicate starts, shuffled long transcripts, rate changes and shifts that reorder or merge cue starts. Power behavior tests verify no hidden tracking, immediate refresh on reopening, changed subtitle-track invalidation, and no synchronous playback-state queries during ordinary playback. Existing smoke tests exercise seeks, completion, media keys, transcript following, visual synchronization, episodes, sleep assertions, PiP, clip export and fullscreen controls. A targeted intro/outro suite validates the final auto-skip cache change.

## Measurement method

Baseline is the installed build after the previous four playback optimizations. Candidate differs by the two changes above and regression checks; the existing headless benchmark harness is identical. Both are release builds linked to the same local mpv libraries.

For each of windowed and simulated fullscreen playback, run Baseline → Optimized → Optimized → Baseline → Baseline → Optimized. Each run uses a fresh path to the same 120-second H.264/AAC fixture with embedded subtitles, opens/closes both subtitle panels, waits for the same warmup, then takes four 5-second samples: 60 sampled seconds per build/mode. No test/build workload runs concurrently. Your existing Player process is not controlled or restarted.

CPU time and kernel energy estimates come from proc_pid_rusage RUSAGE_INFO_V6, with the measured machine's 125/3 Mach timebase. CPU percentages are relative to one core. GPU activity is per-process accumulatedGPUTime divided by wall time; it is not watts or percentage of available shader throughput.

The headless driver renders at 30 Hz; fullscreen state is simulated without displaying windows or touching the pointer. This differs from visible playback. Smoke mode suppresses system Now Playing publishing and Finder metadata writes. The combined changes are compared, not attributed individually. Short-run estimates and background system load vary; these data do not establish total app power or battery-life improvement.

Validation result: **128 unit tests and 472 headless checks passed**. The broad regression pass preceded the final one-line auto-skip cache correction; power behavior and intro/outro checks passed on the final build. The initial no-state-polling failure caught that remaining auto-skip query; it was fixed rather than relaxing the check. Release build, strict code-signature verification and whitespace checks also passed.

## Results

Three 20-second runs per build and mode. Values below are means; CPU is percent of one core.

| Mode | CPU before → after | Relative CPU change | CPU estimate mW before → after | GPU execution % before → after |
|---|---:|---:|---:|---:|
| windowed | 23.57% → 23.54% | -0.12% | 31.53 → 30.49 | 13.72% → 13.43% |
| fullscreen | 26.33% → 25.26% | -4.06% | 25.13 → 25.37 | 13.54% → 13.21% |

Windowed CPU is essentially unchanged. Fullscreen CPU averaged about 4.1% lower, but the run ranges overlap substantially: baseline 25.01–27.81%, optimized 22.73–27.90%. The last fullscreen pair was effectively tied. The result does not establish a consistent 4.1% saving. GPU activity and CPU energy estimates show no convincing repeatable improvement.

The functional tests demonstrate eliminated hidden-transcript work and state polling. This 60-cue fixture does not measure the indexed lookup benefit on a long visible transcript; no whole-app CPU reduction is claimed for that case. No battery-life percentage or total application wattage is inferred.
