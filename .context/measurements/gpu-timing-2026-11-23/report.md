# Efficient playback profile and GPU timing experiment — November 23, 2026

Later same-day update: the optimization was integrated, validated and installed with an app-local libmpv. See the [bundled installation and fresh VLC comparison](../bundled-mpv-2026-11-23/report.md). The “not installed” statements below describe this original experiment's state, not the later installation.

## Result and status

Disabling mpv's internal OpenGL elapsed-time queries reduced visible fullscreen playback CPU by **10.3%** and per-process GPU execution time by **40.8%** in this repeated experiment. This is a resource reduction, not a measured increase in battery runtime.

| Metric | Timing enabled | Timing disabled |
|---|---:|---:|
| CPU mean, % of one core | 11.15% | 10.01% |
| CPU range, three trials | 10.69–11.48% | 9.70–10.16% |
| GPU execution / wall time mean | 5.27% | 3.12% |
| GPU range, three trials | 5.14–5.35% | 3.03–3.19% |

The absolute CPU difference is 1.14 percentage points of one core. A separate installed-app control measured 11.24% CPU and 5.11% GPU time, close to the rebuilt library's enabled arm. The primary comparison uses the **same rebuilt library and app executable** in both arms, changing only `PLAYER_MPV_DISABLE_GPU_TIMERS=0` or `1` between fresh launches. This isolates the switch from differences between Homebrew's compiler/build and the local rebuild.

**Not installed:** the normal Player binary and Homebrew libmpv were not replaced. Experimental app copies live under `/tmp/player-gpu-timing-2026-11-23/{visible,headless}/Player.app`. The experiment establishes a reason to integrate a maintained app-local patch or upstream option, not a completed production rollout. The variable is specific to this patched library and has no effect on stock mpv.

## Patch and build provenance

- Official mpv tag `v0.42.0`, downloaded from `https://github.com/mpv-player/mpv/archive/refs/tags/v0.42.0.tar.gz`.
- Archive SHA-256 `bcfebbfa2b65a6d88dc97ea18117831072373e38b5785a2afb874ed4df5070dd`, matching the installed Homebrew formula.
- [disable-gpu-timers.patch](disable-gpu-timers.patch) adds an initialization-time environment check in `video/out/opengl/ra_gl.c:gl_timer_create`. With value `1`, it returns `NULL`. `timer_pool_create/start/stop/measure` already tolerate unavailable timers. GL functions are not hidden, replaced with stubs, or suppressed globally.
- The patch disables diagnostic elapsed-time queries only. The six Efficient scaler settings, hardware decoding policy, draw path, flush/presentation and pacing configuration are unchanged. Internal per-pass timing statistics become unavailable.
- Meson/Ninja were installed in a temporary Python virtual environment. Release libmpv was built using existing Homebrew dependencies, `--buildtype=release`, `--sysconfdir=/opt/homebrew/etc`, `-Dcplayer=false -Dlibmpv=true -Dbuild-date=false -Djavascript=enabled -Dlua=luajit -Dlibarchive=enabled -Duchardet=enabled -Dvulkan=enabled -Dmanpage-build=disabled -Dhtml-build=disabled`. No global package or Homebrew library was modified.
- Visible app is a copy of the installed normal app, with only its dependency load path rewritten to bundled `Contents/Frameworks/libmpv.2.dylib` and its signature renewed. Headless validation uses the existing dist executable, which has the newer smoke-only quality-selection metadata harness. All copies passed strict/deep code-signature verification.
- Installed/source executable SHA-256: `8121c315369558efa09b11d996653761fc2cf490542fbe3d3cccdf341bafa14f`.
- Visible experimental executable SHA-256: `8ce68858ff5f76cec427a80168cbecd62649dc35795b3b511aed3ff967bc2e72`.
- Bundled library SHA-256 in both copies: `93eb3fee70a82376f8d55790a93154f00ebbce804500a450174fe1bc1287e656`.
- `build-artifacts.json`, `configure.log`, `build.log`, `build-tools.log`, `config.h`, and Meson introspection JSON retain the configuration and artifacts. Build warnings include OpenGL deprecation and the existing libarchive dependency targeting macOS 27.2 while the local build targets 27.0; the tested binaries loaded and completed validation successfully.

## Visible measurement method

1. Installed stock control, then enabled 1 → disabled 1 → disabled 2 → enabled 2 → enabled 3 → disabled 3. All six comparison runs completed before the user's desktop-control break. No failed resource trials were discarded.
2. Same local `/tmp/player-vlc-comparison/Playback comparison.mkv`: 180.846 seconds, 720×404 H.264 at 24000/1001 fps, AAC, English SubRip track. Muted, saved quality temporarily Efficient. Each fresh app seeks to 30 seconds; loaded-image/environment checks and at least five seconds settling precede about 40.2 seconds sampling. GUI/tool latency creates small segment-start differences.
3. Normal visible app, native fullscreen 1512×949 points / 3024×1898 backing pixels. No smoke/benchmark flags, forced render timer, renderer-counter wrappers, screenshots or stack sampling during these resource runs. Other test processes and compilers were stopped.
4. Every checkpoint verifies AC power, active foreground app, onscreen fullscreen dimensions, Player's playback assertion, no other Player playback assertion, valid CPU counters and presence of per-process GPU counters. Successive deltas are monotonic. `vmmap` confirms the loaded experimental library for each candidate run; the test switch is verified from the process environment without retaining unrelated environment variables.
5. CPU is process user+system time from `proc_pid_rusage`, converted with live Mach timebase. GPU is the measured PID's accumulated IORegistry GPU execution time divided by elapsed wall time. Whole-device energy channels are retained but not attributed to Player. Display, WindowServer and external decoding services are outside these process totals.

Other applications, temperature and CPU/GPU frequencies were not controlled. AC was attached with charging paused at 80% in the recorded preflight states. Narrow non-overlapping trial ranges support the observed effect for this workload; they do not establish universal savings. VLC was not rerun in this experiment. Do not combine these means with an older VLC run as a new matched benchmark.

## Playback and picture validation

- All **25 headless render checks** passed using a 24 fps fixture with subtitles. They cover playback cadence/content, paused inactivity, seek, subtitle redraw, exposure, resize, resume, quality switching and Automatic power selection. See `validation/render-subtitles.json`. An initial no-subtitle fixture also passed, but the subtitle-bearing fixture is the authoritative regression run.
- Separate headless cadence runs use the comparison clip and actual Efficient settings with VideoToolbox verified. Timing enabled: 23.984 fps, 348 new frames/draws, 1044 queries. Disabled: 23.953 fps, 349 new frames/draws, **zero queries**. Neither added renderer or decoder drops. Counter snapshots span about 14.5 seconds because statistics publish periodically.
- Captures at seconds 35, 57 and 75 have **identical decoded RGBA pixels** between enabled and disabled modes. `validation/pixel-comparison.json` records raw-pixel hashes; both PNG sets are retained.
- Cadence/capture checks are separate from resource measurements. They verify pipeline behavior, not independent physical-display frame presentation. Normal visible Player does not expose frame-drop counters; no zero-drop claim is made for those resource windows.

## Fresh profiles and remaining CPU

`profile/` contains a 20-second native `sample` capture at a requested 2 ms interval of the installed app playing Efficient fullscreen. Per-thread CPU counters account for 99.45% of process CPU time. Process CPU was 13.50% of a core, of which the main thread used 6.68% (49.5%). Among 453 main-thread samples not ending in recognized waits, 220 are video rendering, 119 other AppKit/run-loop work, 108 SwiftUI/AttributeGraph and 6 playback-model sampling. Rendering includes 17 non-wait timing-query samples and 71 presentation samples. The query path includes `gl_timer_stop → glEndQuery_Exec → driver submission`.

`profile-off/` contains the final 20-second visible verification after the desktop break, with the patched library and timers disabled. Playback/visibility remain valid at all checkpoints; thread counters cover 99.87% of process CPU. There are **no sampled GPU timer-query paths**. Rendering accounts for 182 of 250 non-wait main-thread samples, including 103 presentation samples. Main-thread CPU is 3.54% of a core (43.0% of this capture's 8.23% process total).

These separate sampled captures are **not the controlled performance A/B**: the first uses stock libmpv and the second was collected later, after the desktop break. Profiling overhead, segment alignment and system state differ. Stack proportions after excluding waits are not exact on-CPU shares; do not claim a 39% total CPU reduction from these two profiles. The accepted improvement is the repeated unprofiled 10.3% CPU result above.

Drawing and buffer presentation remain useful targets. A VLC-style `CAOpenGLLayer` presentation prototype could be measured later, but these stacks do not establish duplicate copies, redundant flushes, or a guaranteed gain from changing layer type.

## Restoration and reproduction

The experimental process was closed. Original quality **Automatic**, volume **70%**, and unmuted volume **70%** were restored. Installed executable hash was checked unchanged; normal `/Applications/Player.app` was reopened on its history screen and Automatic verified in Settings. History still has 17 entries; only the temporary comparison clip's resume position changed. See `restoration.json`.

To repeat, rebuild the pinned source with the patch/options above, package copies as in `prepare_apps.py`, run `headless_validate.py` and the subtitle-bearing `--smoke-test --headless --render-test`, then use the visible app with the switch set on launch. Seek/fullscreen setup requires native UI control; `visible_trial.py on|off <trial>` validates and captures the already-prepared app. Run `analyze_trials.py` after three runs per mode. Paths in these scripts identify this investigation's temporary artifacts and must be recreated or adjusted if `/tmp` has been cleared. Preserve user settings before testing.

`results.json`, `summary.json`, per-trial JSON/JSONL and loaded-image maps are the resource evidence. Profiling scripts, raw stacks, counters, analysis, validation artifacts and patch are retained alongside this report. No production source or dependency-policy change was made by this experiment.
