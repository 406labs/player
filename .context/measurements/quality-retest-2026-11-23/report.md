# Playback resource usage retest — November 23, 2026

Efficient averaged **26.6% less CPU** and **39.1% less per-process GPU execution time** than High Quality in this matched workload. Automatic selected exactly the High Quality scaler options on AC power; its measured range overlaps High Quality. These are resource measurements, not total app watts or battery-life estimates.

| Setting | CPU mean (trial range), % of one core | GPU execution / wall time mean (trial range) |
|---|---:|---:|
| Efficient | 6.97% (6.84–7.14) | 4.17% (3.99–4.42) |
| High Quality | 9.50% (8.82–10.13) | 6.85% (6.43–7.44) |
| Automatic on AC | 9.63% (9.36–9.81) | 6.54% (5.91–7.11) |

## Method and validation

- Three alternating trials per setting; each measured approximately 30.1 seconds after ten seconds settling. Order: High Quality, Efficient, Automatic, Automatic, Efficient, High Quality, Efficient, High Quality, Automatic. No failed trials were excluded.
- Same local 720×404 H.264/AAC episode excerpt, 24000/1001 fps, starting at 30 seconds, with its subtitle track. Each capture covers approximately seconds 40–70. Muted, 3024×1918 backing surface, normal AppKit layer/callback rendering with no forced draw timer.
- Explicitly headless smoke-test windows with the fullscreen layout. This is full-resolution rendering, **not a fresh measurement of the user's visible app**. System Now Playing/Finder integration is suppressed by smoke mode. Opt-in draw/query counters are enabled equally in all arms.
- The harness selects the real `PlayerPreferences.videoRenderingQuality` setting. No direct scaler overrides were supplied. Metadata validates all six active scaler properties, the chosen setting, backing dimensions, and VideoToolbox hardware decoding.
- Across all trials, cadence was 23.956–23.994 fresh frames/second with zero additional renderer or decoder drops. Raw frame counters and timestamps are retained in each trial's result file.
- AC power was verified at all seven measurement checkpoints in every trial. Battery was at 80%, AC attached but not charging. Automatic's battery-mode resource usage was not physically measured in this run; the switching behavior was tested separately in the implementation's simulated-power tests.
- The existing normal Player instance (PID 8262) stayed open and idle. All checkpoints confirmed no other Player instance held an active video-playback assertion. That instance still loads the previous bundle retained during installation, so it needs reopening to use Automatic. Its saved rendering choice was Efficient; no normal user settings or windows were changed by these tests.
- CPU is process user+system time, converted using the helper's live Mach timebase. GPU is IORegistry `accumulatedGPUTime` for the measured process divided by wall time, not shader utilization or total-device GPU utilization. All intermediate counters were valid and monotonic.
- Raw IOReport energy channels are retained in `samples.jsonl`, but whole-device CPU/GPU energy includes unrelated applications and is not attributed to Player here. Other applications, CPU/GPU clock frequencies, and temperature were not controlled.

## Interpretation

The non-overlapping Efficient/High Quality ranges support a consistent relative improvement in this workload. Exact percentages vary with clip, output size, hardware, system activity, and visibility. Earlier tests used shorter windows and different settling/clip intervals, so the change from the earlier 17% CPU / 35% GPU reduction is not a new optimization gain.

There was no battery-discharge test, and these percentages must not be converted into a claimed battery-runtime improvement. No new VLC comparison was run.

## Reproduction and artifacts

`measure.py` launches one fresh process per run using `--smoke-test --headless --energy-benchmark --energy-fullscreen`, with `PLAYER_ENERGY_QUALITY`, `PLAYER_ENERGY_START=30`, and `PLAYER_ENERGY_LARGE_SURFACE=1`. It validates the actual setting and renderer before sampling. `measure.m` is the measurement helper; compile with:

```sh
clang -O2 -fobjc-arc measure.m -o measure -framework Foundation -framework AppKit -framework IOKit
python3 measure.py
```

The candidate differs from the installed automatic-quality build only by smoke-harness setting selection and metadata output. The production renderer and quality policy are unchanged. The installed app was not replaced for this measurement-only change.

- `results.json`, `summary.json`, and the per-trial directories contain all accepted data.
- `binary-sha256.txt` identifies the measured release executable.
- `environment.json` identifies the media, installed executable, and power state.
- `build.log` retains the successful release build; `git diff --check` passed.
