# Duplicate draws and render-pass overhead — November 22, 2026

## Result

No steady-state duplicate video draws were found in the corrected hidden playback workload. Callback coalescing and mpv update-flag gating are implemented, but the three matched windowed trials show **no demonstrated steady-playback CPU or GPU improvement**.

| Metric | Previous callback policy | Coalesced + update flags |
|---|---:|---:|
| CPU, percentage of one core | 13.51% | 13.35% |
| Per-process GPU execution time / wall time | 5.63% | 5.63% |
| CPU trial range | 12.52–15.38% | 12.73–13.87% |
| GL draw calls per new video frame | 5 | 5 |
| GPU elapsed-time queries per new video frame | 7 | 7 |
| Renders without a queued frame during sampled steady playback | 0 | 0 |

The CPU mean differs by 0.16 percentage points (1.2% relative), much smaller than run variation; GPU mean differs by 0.006 percentage points. No battery-life improvement is established. The per-process CPU energy estimates also overlap: 38.78 mW versus 38.55 mW averaged across trials. These accounting estimates are not total application/device power. GPU execution-time percentage is not shader utilization or watts.

## Changes

- Coalesce render notifications from mpv workers into at most one pending main-run-loop delivery. Clear the pending flag before handling updates, so a notification arriving during delivery schedules another delivery.
- Call `mpv_render_context_update` on the main render thread with the GL context current; request a display only for `MPV_RENDER_UPDATE_FRAME`. Advanced-control mode remains disabled.
- Preserve normal AppKit exposure, resize and reparent redraws: the actual `draw` method is not gated on the presence of a new decoded frame.
- Add opt-in counters for callbacks, queued deliveries, no-frame updates, frame kinds, GL draw submissions and GPU timer queries. Diagnostic GL wrappers only load when `PLAYER_RENDER_STATS` is set.
- Correct the energy harness to use normal AppKit layer display instead of a forced 30 Hz draw timer. Add a render regression test that uses this normal display path.

## Measurement correction

The old headless harness called `draw` at 30 Hz even though this layer-backed NSOpenGLView also receives normal AppKit redraws while hidden. Preliminary experiments that additionally called `draw` or `displayIfNeeded` from render callbacks likewise produced an extra redraw per video frame. Those experiments were discarded; a stack capture distinguished direct callback drawing from `_NSOpenGLViewBackingLayer` drawing during Core Animation commits.

Both arms of the accepted comparison use the corrected harness. In all six steady 20-second windows, every counted render consumed a new video frame, with zero empty-frame redraws and zero repeated/redraw-frame flags. Startup and panel-transition redraws occur before measurement. Earlier hidden benchmark absolute CPU/GPU figures are therefore not directly comparable to these corrected figures. **Prior measurements of the user's real running Player were not made with the hidden driver and are unaffected by this correction.**

The corrected workload renders all video frames through the normal layer path; removing the synthetic timer is a measurement fix, not a claimed production optimization.

## Render-pass findings

The existing mpv pipeline executes five GL draw calls and seven elapsed-time queries per frame for this workload. The query count includes non-draw work such as upload/OSD timing, so it is not a count of actual Metal render passes. Production scaling, subtitle rendering, color handling, presentation, and hardware decode settings remain unchanged.

mpv 0.42's OpenGL backend creates elapsed-time queries when query support is available. Ending those queries appeared in the previous live profile's driver-submission stacks. There is no exposed mpv option in the installed build to disable only this timing. Hiding required GL entry points would risk context initialization or correctness; no such workaround was installed. A targeted upstream/backend change would be needed to evaluate removing this cost safely.

The installed mpv defaults also include Lanczos scaling, sigmoid upscaling, and corrected/linear downscaling. Reducing render passes by selecting simpler filters would change the quality policy; this patch does not make that tradeoff. Coalescing removes redundant queued work in bursts, but measured steady playback already delivered roughly one notification per frame.

## Reproduction and limits

- Six alternating trials: baseline, optimized, optimized, baseline, baseline, optimized; 20 seconds each after opening/closing the subtitle panels and a four-second warmup.
- Synthetic local 720×404 H.264 video at 24000/1001 fps, AAC audio, embedded subtitles, muted playback, hidden window, isolated smoke-test storage, Finder/system Now Playing integration suppressed.
- One instrumented release binary selects the previous callback policy with `--smoke-test --energy-legacy-render`; all other rendering, diagnostics and harness code is identical between arms. The baseline path reproduces the previous schedule-every-callback policy, with the same lightweight counter lock as the candidate.
- Windowed comparison binary SHA-256: `a640cf2a527a37f32ac8e19bcd1d8f6e4a66ed52725724b1ef4f2512b53effaf`.
- Final diagnostic/validation build SHA-256: `612626834d5efe2e6e3eac482d2ebf3fb1f419c58fe22e6e8d54f2f01b15dd72`. Production rendering code is unchanged from the comparison binary; the final build adds render regression checks and timestamp/drop-count diagnostic output.
- macOS process CPU counters use the verified host timebase of 125/3 ns per tick; per-process GPU accumulated nanoseconds come from IORegistry. Raw snapshots, trial logs and scripts are archived alongside this report.
- The Mac was on battery power. No other Player process was running during the accepted measurements. Background applications and thermal/scheduling variation were not controlled.
- This is a matched hidden workload, not a fresh measurement of the user's visible playback or a VLC comparison. There is no evidence here of a production battery-life improvement.

## Validation

- 128 unit tests passed (`./scripts/test.sh`).
- 316 explicitly headless checks passed: render 10, energy behavior 27, seek 18, visual subtitle sync 80, PiP 122, fullscreen controls 51, completion 8.
- New scheduler checks cover an 800-notification concurrent burst coalescing to one delivery, a notification during delivery being retained, and safe retirement with queued work.
- New render checks use no forced draw driver and cover real rendered pixels, roughly 24 fps cadence, idle paused rendering, paused seek, subtitle visibility changes, exposure, resize, resume, and a hidden window.
- A further matched pair on the final diagnostic build again rendered one new frame per draw, with **zero additional renderer or decoder drops** during measurement. There were 2 startup renderer drops in each arm before measurement. Exact counter timestamps give 23.93 fps for the previous policy and 23.94 fps for the coalesced policy, consistent with the 23.976 fps source and integer frame-count boundary effects.
- That confirmation pair measured 12.66% → 12.29% CPU and 5.18% → 4.86% per-process GPU activity. It is a single pair and does not establish a saving beyond the overlapping multi-run results above.
- The final installation build removes an unsupported, optional diagnostic property read; no production rendering changes followed the validated build.
- Release build, strict/deep code-signature validation and `git diff --check` passed. Installed `/Applications/Player.app`, verified its signature and matched its binary to the built bundle. Installed SHA-256: `fa2b2216d936669897f99e4ac01ec860a20520f04d176ed2c95b98401a12d4e9`. Previous installed bundle retained at `/tmp/player-render-energy/Installed-before.app`.

## References

- [mpv 0.42 render API](https://github.com/mpv-player/mpv/blob/v0.42.0/include/mpv/render.h): coalescing, update flags, redraw/frame semantics and advanced-control requirements.
- [mpv OpenGL timer implementation](https://github.com/mpv-player/mpv/blob/v0.42.0/video/out/opengl/ra_gl.c) and [GL loader](https://github.com/mpv-player/mpv/blob/v0.42.0/video/out/opengl/common.c): query support/loading and elapsed-time queries.
- [mpv video pipeline](https://github.com/mpv-player/mpv/blob/v0.42.0/video/out/gpu/video.c): scaling, pass timing and subtitle/OSD composition.
- [Apple layer-backed views](https://developer.apple.com/documentation/appkit/nsview/wantslayer): layer backing applies to the child view hierarchy.
