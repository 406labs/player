# Player scaling investigation — November 23, 2026

## Finding

Scaling policy accounts for measurable rendering work. Replacing the whole scaling pipeline with simple bilinear filtering reduced GPU execution time by **35%** and average process CPU by **17%** in this matched workload, but visibly softened the enlarged picture. Changing only chroma scaling removed two draw calls per frame and averaged **9% lower CPU / 8% lower GPU execution time**, with overlapping run ranges. This smaller saving is uncertain and needs longer visible playback validation before treating it as a reliable production improvement.

No production rendering defaults or installed app were changed. The code changes extend the isolated energy harness to compare mpv properties and capture its rendered output. No offscreen-rendering optimization was attempted.

## Repeated measurements

Three 20-second trials per configuration, interleaved in the order recorded in `repeat.py`. Pilot runs were excluded from these averages.

| Configuration | CPU mean (range), % one core | GPU execution / wall time, % (range) | GL draws / frame | GPU timer queries / frame |
|---|---:|---:|---:|---:|
| Current Player | 8.99 (7.50–9.94) | 6.43 (5.74–6.82) | 5 | 7 |
| Bilinear chroma only | 8.20 (7.98–8.55) | 5.89 (5.63–6.16) | 3 | 5 |
| Bilinear chroma, sigmoid disabled | 8.58 (8.17–9.03) | 6.30 (6.22–6.36) | 3 | 5 |
| Simple bilinear pipeline | 7.43 (7.13–7.71) | 4.17 (4.02–4.32) | 1 | 3 |

All 12 trials retained VideoToolbox decoding, rendered approximately 23.94–23.99 fresh frames per second, and had zero additional renderer/decoder drops, empty draws, repeats, or exposure redraws in the sampled counter intervals. Stats timestamps are independent of the CPU/GPU snapshot boundaries; cadence uses the stats interval itself. Draw calls and timer queries are not counts of Metal render passes.

Disabling sigmoid processing did not improve the repeated chroma-only result. The initial single-run improvement did not reproduce clearly; there is no reason from these results to include that change.

## Why VLC's source was useful

[VLC 3.0.24's OpenGL helper](https://github.com/videolan/vlc/blob/3.0.24/modules/video_output/opengl/vout_helper.c) configures linear texture filtering, draws the main picture, then draws subtitle regions separately. This identified a simpler scaling policy worth testing. The installed VLC playback log from the previous comparison selected `caopengllayer` with VideoToolbox NV12 (`CVPN`) input. We did not instrument VLC's draw counts in this investigation.

[mpv 0.42's video pipeline](https://github.com/mpv-player/mpv/blob/v0.42.0/video/out/gpu/video.c) defaults to Lanczos scaling, inherited chroma scaling, and sigmoid upscaling. Its separable chroma filtering requires additional texture passes; bilinear chroma uses GPU sampling without those intermediate passes. The measured five-to-three draw reduction confirms that distinction for this clip. [mpv's OpenGL backend](https://github.com/mpv-player/mpv/blob/v0.42.0/video/out/opengl/ra_gl.c) also brackets work with elapsed-time queries. Fewer passes reduce those queries, but we did not disable timing or alter the backend.

These findings explain part of Player's rendering cost. They do not establish that scaling explains the entire earlier Player/VLC visible-playback gap.

## Picture comparison

Open [the interactive frame comparison](comparison.html). It includes native-pixel inspection and three exact-seek timestamps: 35, 57, and 75 seconds. The PNGs came from the app's scaled OpenGL framebuffer, captured separately from timing runs. They are not source-resolution screenshots or an ffmpeg simulation of the scaler.

At 75 seconds, the simple pipeline visibly softens edges and fine detail. Chroma-only captures look much closer to the existing output in this low-resolution, relatively subdued-color clip. This is a limited visual assessment, not proof of imperceptibility for animation, saturated edges, HDR, or other resolutions.

SSIM against current Player, on the central 3024×1280 area excluding letterbox borders:

| Candidate | Y-plane SSIM range | All-channel SSIM range |
|---|---:|---:|
| Bilinear chroma only | 0.99828–0.99856 | 0.99829–0.99860 |
| Chroma + no sigmoid | 0.99723–0.99821 | 0.99738–0.99851 |
| Simple pipeline | 0.98533–0.99568 | 0.99323–0.99749 |

These scores quantify differences from the existing output, not accuracy against a high-resolution reference or a percentage of perceived quality. Raw results are in `quality-metrics.json`. Each comparison used ffmpeg's `crop=3024:1280:0:320,format=yuv444p` on both images followed by `ssim`.

## Configuration and limits

- Same copied local 720×404, 24000/1001 fps H.264/AAC episode excerpt as the previous comparison: `/tmp/player-vlc-comparison/clip.mkv`. Start at 30 seconds, then four seconds to settle before measuring.
- **Headless, full-resolution rendering**, using `--smoke-test --headless --energy-benchmark --energy-fullscreen`, normal AppKit callback/layer drawing, and a measured 3024×1918 backing surface. No synthetic frame timer. This keeps the screen available while exercising the picture-processing pipeline.
- These numbers are **not a new measurement of the normal visible app**. Smoke storage, suppressed system integration, hidden-window composition, instrumentation, and slightly different backing height make absolute values unsuitable for direct comparison with the previous 16.39% CPU / 9.52% GPU fullscreen result.
- AC power throughout; other apps, clock frequencies, and thermal variation were not controlled. CPU/GPU resources are not total app watts or battery-life measurements. CPU variation is substantial, especially the current Player arm.
- Bilinear chroma only sets `cscale=bilinear`. Main Lanczos scaling, sigmoid processing, color management, and downscaling settings remain the same in that experiment.
- Combined additionally sets `sigmoid-upscaling=no`.
- Simple sets `scale=cscale=dscale=bilinear`, `sigmoid-upscaling=no`, `correct-downscaling=no`, and `linear-downscaling=no`. This is a VLC-inspired Player experiment, not a claim of exact VLC rendering equivalence. Downscaling was not exercised by this source/surface combination.
- Pilot-only alternatives `sigmoid-upscaling=no` and `cscale=bicubic_fast` are retained in `pilot-results.json` but were not repeated sufficiently to recommend.
- Candidate release binary SHA-256: `886bb46b96ef22187016677465954c2e58f02fec4642a5bbc396ba20c50458b6`.
- Installed Player remained unchanged: `fa2b2216d936669897f99e4ac01ec860a20520f04d176ed2c95b98401a12d4e9`.

## Validation and reproduction

- Release build and strict/deep signature validation passed.
- `./scripts/smoke-test.sh --headless --render-test`: all 10 checks passed, covering normal callback cadence, pause, seek, subtitles, exposure, resize, resume, and hidden-window behavior.
- `git diff --check` passed.
- `experiment.py` records raw CPU/GPU counters, renderer counters, active scaler properties, surface dimensions, and actual decoder. `repeat.py` reproduces the interleaved sequence; `analyze.py` validates counts/cadence and generates `summary.json`.
- The measurement helper's source is archived as `gpu-snapshot.m`. CPU time uses this Mac's previously verified Mach timebase of 125/3 ns per tick; GPU time is the process's IORegistry `accumulatedGPUTime` delta.

The evidence supports considering bilinear chroma as a modest compromise and offering the simple pipeline as an explicit efficiency choice. It does not support silently replacing the current main picture scaler or claiming a quality-preserving 35% GPU saving.
