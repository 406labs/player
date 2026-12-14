# Development

## Player 1.0

Use the [root CMake build](../README.md#build-from-source) for Qt on macOS, Linux and Windows. The [desktop guide](../src/desktop/README.md) lists the dependencies and platform-specific tests.

The [desktop release workflow](../.github/workflows/release.yml) tests all five OS and CPU combinations. A matching `qt-vX.Y.Z-beta.N` or `vX.Y.Z-rc.N` tag prepares a prerelease draft. Release candidates and final `vX.Y.Z` builds include the additional Player.app ZIP for Mac upgrades. An ordinary push to main runs verification only. Publication is manual. See [release qualification](../src/desktop/BETA.md#packaging-updates).

## Reproducing the original Swift apps

On Apple silicon with macOS 14 or later and Swift 6+, run `brew install mpv pkgconf python` and `./scripts/build-app.sh` to build `dist/Player.app`.

On Ubuntu 24.04 with Swift 6.2+, install `pkg-config libgtk-4-dev libadwaita-1-dev libmpv-dev libepoxy-dev ffmpeg libchromaprint-tools` and run `./scripts/build-linux.sh`. The executable is `.build/release/Player`.

The build downloads and verifies pinned mpv 0.42.0 source, applies Player's GPU-timing patch, and bundles the resulting libmpv inside the app. The first build also installs pinned Meson/Ninja tools into an isolated virtual environment; later builds reuse the cache in `.build/vendor/mpv`. Homebrew still supplies codec dependencies and FFmpeg for subtitle text extraction, so this is not yet a standalone, notarized distribution. See [the libmpv build notes](../Support/mpv/README.md) for the patch, dependency manifest and diagnostic opt-in. Homebrew's libmpv is not modified.

The build script reuses the **Player Local Development** signing identity from the login Keychain when available; `PLAYER_SIGNING_IDENTITY` can select another certificate. Otherwise it uses ad-hoc signing and warns that updates may trigger Keychain prompts. Keep the same signing identity across rebuilds. A self-signed local certificate stabilizes the code-signing requirement, but macOS still assigns it a per-build Keychain partition. Avoiding authorization prompts across updates requires an Apple-issued development or Developer ID identity with a stable Team ID. No full Xcode installation is required.

`./scripts/package-appimage.sh <version>` builds the AppImage. It links the Swift runtime statically and bundles GTK, libadwaita, libmpv, ffmpeg, ffprobe and Chromaprint's `fpcalc` with linuxdeploy (so install `ffmpeg` and `libchromaprint-tools` first), whose GTK plugin also needs `dpkg-dev` and `librsvg2-dev`. Build it on the oldest distribution it should run on.

## Swift tests

On Linux, run `./scripts/test-linux.sh`. On macOS:

```sh
./scripts/test.sh
./scripts/test-pane-layout.sh
swift run Player /absolute/path/to/video.mkv
./scripts/smoke-test.sh
./scripts/smoke-test.sh --interaction-test
./scripts/smoke-test.sh --seek-test
./scripts/smoke-test.sh --render-test --headless
./scripts/smoke-test.sh --energy-behavior-test --headless
./scripts/smoke-test.sh --bookmarks-test --headless
./scripts/smoke-test.sh --intro-test --headless
./scripts/smoke-test.sh --track-preferences-test --headless
./scripts/smoke-test.sh --clip-export-test --headless
./scripts/smoke-test.sh --completion-test
./scripts/smoke-test.sh --media-keys-test
./scripts/smoke-test.sh --sleep-test
./scripts/smoke-test.sh --features-test
./scripts/smoke-test.sh --online-subtitles-test
./scripts/smoke-test.sh --next-file-test
./scripts/smoke-test.sh --next-file-keys-test --headless
./scripts/smoke-test.sh --episode-order-test --headless
./scripts/smoke-test.sh --preview-test
./scripts/smoke-test.sh --pip-test
./scripts/smoke-test.sh --episodes-test --headless
./scripts/smoke-test.sh --folder-test
./scripts/smoke-test.sh --sync-test
./scripts/smoke-test.sh --history-test
./scripts/smoke-test.sh --transcript-test
```

`PlayerCore` contains subtitle parsing, timing transforms, SRT export, progress rules, and durable records. `Player` contains the native interface, mpv controller, video surface, and Finder integration. `MPVBridge` is a small C adapter for mpv's OpenGL render API. Playback runs in-process; no IPC server or listening socket is created. The UI accepts local file URLs only and disables mpv scripts and URL resolver integration.

Routine smoke tests run with a hidden window and no Dock activation. The OpenSubtitles smoke test also verifies that no windows become visible and uses offscreen view captures. Add `--visible` for debugging other modes; `--interaction-test`, `--next-file-test`, `--folder-test` (it checks that file switches keep native fullscreen), and screenshot captures use visible windows. Hidden playback tests still require a macOS WindowServer session and OpenGL; `scripts/test.sh` is fully headless.

The render test checks notification-driven frame cadence and paused seek, subtitle, exposure, and resize redraws without a forced drawing timer. Hidden energy workloads (`--smoke-test --headless --energy-benchmark`) also use the normal layer display cycle. Set `PLAYER_ENERGY_READY` to a readiness-file path and optionally `PLAYER_RENDER_STATS` to a JSON-file path to record frame, GL draw-call, and GPU timer-query counters. `PLAYER_ENERGY_QUALITY` selects the actual persisted-setting path (`efficient`, `highQuality`, or `automatic`) within isolated smoke preferences; metadata includes that choice and the current AC-power status. `--energy-legacy-render` selects the previous callback policy for a matched comparison; it only takes effect in smoke-test mode. These hidden workloads do not establish visible-window battery life.

For scaling experiments, `PLAYER_ENERGY_OPTIONS` accepts a JSON object of mpv property overrides (for example, `{"cscale":"bilinear"}`), `PLAYER_ENERGY_START` selects the starting time in seconds, and `PLAYER_ENERGY_LARGE_SURFACE=1` requests a 1512×949-point content area. Record the actual backing surface, active scaler options, and hardware decoder with `PLAYER_ENERGY_PASSES` (a JSON output path). `PLAYER_ENERGY_CAPTURE_DIR` instead pauses at 35, 57, and 75 seconds, saves the scaled OpenGL framebuffer as PNGs, and exits; create that directory first. Captures force an extra draw and readback, so run them separately from performance measurements. These options are read only by the smoke-test energy harness and do not change normal playback defaults.

Read [Playback performance and battery findings](performance.md) before changing playback efficiency or interpreting benchmark results. It records implemented optimizations, unsuccessful hypotheses, the corrected headless measurement method, visible VLC comparisons, the isolated GPU-timing experiment, and the distinction between resource counters and battery life.

The opt-in PiP pointer test moves the actual pointer, activates Finder, compares the system cursor with its focused appearance, and drags an unfocused PiP window. It requires event-posting permission and restores the pointer afterward. The regular PiP test only checks application cursor selection; it cannot prove that macOS displays that cursor over an inactive app.

Inactive PiP cursors use the undocumented WindowServer `SetsCursorInBackground` connection property, dynamically resolved through CoreGraphics. It is enabled only over resize targets and released on exit or PiP closure. If the hook is unavailable, focused resizing still works. Revalidate this compatibility behavior on macOS upgrades and before distribution.

The smoke test creates synthetic media, uses the real playback renderer, and checks decoding, rendered pixels, playback progression, seeking, pause, subtitle discovery/extraction, and delay application. It also reopens the file to verify saved timing and resume, and checks that the app exits. It suppresses Finder tag/comment changes. Tests use disposable files, not your media collection.

Release builds bundle the codec libraries and ship their license files under `Contents/Resources/Licenses`. Before a wider release: replace the compatibility OpenGL surface with a modern rendering path if required, add Developer ID signing/notarization, and validate HDR, external displays, sleep/wake, accessibility, and large real-world subtitle collections.

Playback API reference: [mpv manual](https://mpv.io/manual/stable/) and [render API](https://github.com/mpv-player/mpv/blob/master/include/mpv/render.h).

Player stores its secrets in one versioned JSON Keychain item named **Player credentials**, cached for the running session. Existing OpenSubtitles credentials are read in place and upgraded on the next save. Credentials saved by earlier versions under the `com.carlos.player.opensubtitles` Keychain service move to `com.406labs.player.opensubtitles` the first time Player reads them. Passwords are never stored. Non-secret preferences stay in UserDefaults. Existing items may require Keychain approval after a signing change; locally self-signed builds can still prompt after each rebuild.
