# Player's libmpv patch

`scripts/build-mpv.py` downloads mpv **0.42.0**, verifies the pinned source SHA-256,
applies `optional-gpu-timers.patch`, and builds a release shared library in
`.build/vendor/mpv/`. Meson and Ninja versions are pinned in an isolated virtual
environment. Source/patch/toolchain/options/Homebrew package versions identify
the build cache; the installed manifest records these inputs and the library hash.

`scripts/build-app.sh` builds against those headers and bundles/signs the library
in `Player.app/Contents/Frameworks`. It also includes the build manifest, patch,
and upstream copyright/license files. Homebrew's libmpv is never changed.
Transitive codec libraries still come from Homebrew: this is a reproducible
recipe with recorded local dependencies, not a hermetic or standalone distribution.

The patch makes OpenGL elapsed-time queries opt-in through
`PLAYER_MPV_GPU_TIMERS=1`. Normal playback uses mpv's existing optional-timer
fallback. Drawing, synchronization, hardware decoding and scaler selection are
unchanged; internal per-pass GPU timing statistics are unavailable by default.
Use the opt-in only for diagnostics, not for ordinary energy measurements.

For example, after quitting other Player instances:

```sh
open -n dist/Player.app --env PLAYER_MPV_GPU_TIMERS=1
```

The old experiment's `PLAYER_MPV_DISABLE_GPU_TIMERS` variable is not used here.
See [performance findings](../../docs/performance.md) for the measured benefit,
validation and measurement limits. After changing mpv versions, re-check the
optional-timer fallback, validate actual query counts and pixel/cadence behavior,
and rerun the headless renderer, PiP, fullscreen and subtitle regression checks.
