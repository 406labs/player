# Qt desktop beta qualification

[Issue #33](https://github.com/406labs/player/issues/33) · 12 December 2026 · ARM64 desktop preview

**Keep the Swift apps as the release builds.** The Swift reference is the prototype worktree baseline at `94b2a5c`. Recheck newer changes on main, including software rendering quality, waveform decoding and clip export. Test Qt side by side with its own data directory. The checks here cover the preview on an Apple M4 Pro, Windows 11 Pro ARM64 in UTM and Ubuntu 26.04 ARM64 in UTM. No automatic migration, release feed, system file associations or default player changes are enabled.

Run commands from `prototypes/qt-player`. [Setup and dependencies](README.md#try-it) include separate instructions for each host.

## 1. Stability

| Host | CTest | Packaged playback checks | Separate Settings test |
| --- | --- | --- | --- |
| macOS | 8 passed | 200 passed | Offscreen only |
| Ubuntu | 6 passed | 199 on Xvfb | Private Wayland compositor, 104 hovers, 122 video swaps and two additional file descriptors |
| Windows | 6 passed | 199 passed | Private desktop, 468 page switches and 19 reopens from the extracted ZIP |

The Ubuntu private Wayland run also passed 197 playback checks. Two absolute placement assertions are specific to platforms where the app controls window placement. Both VMs use CPU video rendering. Hardware video acceleration was exercised on the Mac.

Run a one-hour test with generated media and temporary settings. The script supplies `--headless`. For Linux, prefix the command with `xvfb-run -a` or use an isolated display. On Windows use the MSYS2 shell and a Windows path for the log.

```sh
PLAYER_QT_STALL_LOG="$PWD/stalls.log" PLAYER_QT_SOAK_SECONDS=3600 \
  bash smoke.sh /absolute/path/to/player-qt
```

Each cycle changes episode, seeks, checks a settled preview and four resize widths, selects all six shared Settings pages, then enters and leaves fullscreen and PiP. [PlaybackSoak.h](PlaybackSoak.h) checks playback advancement, image orientation, UI ticks and file descriptor or handle growth. Each line reports resident memory at the same point in the cycle. A tick of at least two seconds or more than 128 extra descriptors or handles after warm-up fails the run. Review memory values separately. A passing run does not prove absence of leaks.

The corrected one-hour runs all passed. These used the build immediately before the per-file save timer fix and performance instrumentation. The shorter tests below used the updated packaged executables.

| Host | One-hour cycles | Settings selections | Longest test tick | Updated preview |
| --- | ---: | ---: | ---: | --- |
| macOS | 596 | 3,576 | 1,234 ms | 164 cycles in 20 minutes |
| Ubuntu | 667 | 4,002 | 609 ms | 227 cycles in 20 minutes |
| Windows | 596 | 3,576 | 1,274 ms | 157 cycles in 15 minutes |

The one-hour runs held 20 descriptors on macOS and 17 on Linux. Windows varied between 1,011 and 1,032 handles. From the midpoint to completion, Ubuntu resident memory went from about 375 to 378 MiB. Continue watching it across longer real-media sessions. The test tick includes synchronous offscreen rendering and image readback, so it cannot measure interactive input latency. The separate Windows test recorded a maximum gap of 146 ms on the extracted preview.

Earlier attempts exposed a 2.169 s gap during a Windows episode change and a 2.961 s gap on macOS with Settings closed. The original test loop retained deferred deletions. The corrected loop dispatches them between frames, as the application's main event loop does. Discard the earlier memory measurements. The successful repeats leave the cause of the two pauses unresolved. [Watchdog logs](README.md#windows-11-arm64-in-utm) are opt-in, local heartbeat samples. They do not contain crash stacks. Capture a native trace for any new freeze.

## 2. Feature parity

Use the [current audit](PARITY.md#implementation-update) and the [Swift comparison procedure](README.md#checking-each-port-against-macos). The original gap list in that audit describes an earlier build.

- A VideoToolbox decoder change could silently swallow the first previous-frame command. The Mac waits for playback to restart before stepping. Seeking or resuming cancels the pending command.
- A periodic save inherited from the last file could replace the completed position just after restart. The timer now starts with each file and resets after saving. The test checks the timer during a file change.
- Focused waveform and clip controls consume arrow keys for precise adjustments. Escape cancels subtitle dragging. The shortcut sheet describes fine and scoped changes. Held transport and episode keys no longer repeat F8, P, N, F7 or F9.
- Watch for focus and accessibility with a real window manager, screen reader, inactive PiP and multiple displays. Exercise actual media keys, power-source changes, credential prompts, Finder automation on macOS and live online services independently. Automated service tests use fixtures.

## 3. Performance

Build the Swift reference and the Qt bundle with the same libmpv. For the measured runs the Qt CMake configuration used `MPV_LIBRARY` and `MPV_INCLUDE_DIR` from the repository's patched `.build/vendor/mpv/install` tree.

```sh
ffmpeg -nostdin -loglevel error -f lavfi -i 'testsrc2=size=1280x720:rate=24:duration=70' \
  -c:v libx264 -threads 3 -preset veryfast -pix_fmt yuv420p fixture.mp4
python3 compare-macos.py ../../.build/release/Player \
  'build/Player Qt.app/Contents/MacOS/Player Qt' fixture.mp4
```

The script alternates the launch order over three pairs. It checks VideoToolbox decoding and a 2240 × 1440 video surface, uses Efficient settings and samples process CPU time for 20 seconds after warm-up. Memory is resident size at the end of each sample. Swift counts frames between periodic snapshots. Qt counts for an extra two seconds so the last CPU sample precedes exit. Both use libmpv new-frame flags and drop counters.

With the VMs stopped, both implementations sustained about 24 fps and reported zero render or decoder drops over three runs each. Median resident memory was 155.7 MiB for Swift and 180.6 MiB for Qt. Process CPU medians were 13.34% and 14.04% of one core respectively. The CPU ranges overlapped. The sample is too small to rank efficiency.

This is a synthetic video-only playback test. Compare idle wakeups, hover response, audio, high-resolution media, actual onscreen frame pacing, GPU time and energy use on physical hardware before making a performance or battery claim.

## 4. Data migration

On macOS, supply a private directory containing copies named `Preferences.plist`, `History.json` and `Playback/`. Never put those copies in source control. The check uses a temporary Qt profile, bypasses the player and reports counts without media names.

```sh
'build/Player Qt.app/Contents/MacOS/Player Qt' --headless --check-migration "$copies"
```

The check decoded and re-encoded 1,315 playback records without semantic differences, including per-track timing and unknown fields. An absent bookmarks list is equivalent to an empty one. All seven recent files were available and passed the independent Qt save and reload check. Two custom themes were read. Repeating the import preserved the recent list and key set. Source checksums were unchanged.

The optional [preferences importer](SwiftPreferences.cpp) accepts version 3 paired palettes, fills only missing Qt keys and omits external services and credentials. Earlier themes, global track choices, moved files, disconnected volumes, opaque file references and interrupted upgrades still need coverage. Keep backups and demonstrate rollback before enabling an upgrade.

## 5. Distribution

[qualify.sh](qualify.sh) configures a Release build, runs CTest, stages a local preview, checks it headlessly and verifies the generated SHA-256 manifest. Use a fresh output directory. Set `PLAYER_QT_SOAK_SECONDS` to append a longer test. The script leaves installation and publishing to a separate process.

```sh
bash qualify.sh build preview
```

- macOS needs Homebrew Qt including QtSvg, macdeployqt, FFmpeg and Python 3.9+. The [staging script](stage-macos.sh) bundles FFmpeg and FFprobe, checks linked libraries inside the bundle, signs ad hoc and creates a ZIP. The preview is for local testing. Developer ID signing and notarization remain open.
- Ubuntu needs dpkg-dev, Xvfb and xauth. CPack produces an architecture-specific DEB with system dependencies. The test extracts the package and runs it under Xvfb. A simulated install resolved dependencies in the Ubuntu test VM. Set `PLAYER_QT_TEST_WAYLAND=1` with Weston and an accessible render node for the separate Wayland run. Verify installation and removal on a fresh system.
- Windows uses MSYS2 CLANGARM64 with LLVM tools and Mesa. [Staging](stage-windows.sh) bundles Qt modules and runtime DLLs, tests with a restricted PATH and produces an unsigned ZIP. Extract the whole folder. Use `Player-VM.cmd` for llvmpipe in UTM. The ordinary executable uses the platform default. The package keeps Mesa under the software-specific filename to avoid shadowing the system OpenGL library.

Before public distribution, verify clean machines and physical graphics hardware, review dependency licenses and notices, automate signed builds and test installation, updates and rollback on each platform.

## 6. Transition

Keep the current app available through a side-by-side beta. Revisit promotion when freeze reports are resolved, interactive parity and performance have been evaluated, the full upgrade and recovery path is verified, and the packages meet release requirements. Only then switch the default download and file associations. Keep the original profile available for rollback.
