# Qt desktop playback prototype

This standalone C++ and QML executable exercises the shared desktop UI proposed in [Player issue #33](https://github.com/406labs/player/issues/33). It mirrors the compact transport rail and Mineral colors and keeps libmpv in-process. The shipping Swift applications and their history stores are independent. The prototype saves resume positions in its own Qt settings.

## Try it

From the repository root, with CMake, a C++17 compiler, Qt 6 Quick, OpenGL and Widgets development files, libmpv (mpv 0.38 or later), and FFmpeg on PATH:

```sh
cmake -S prototypes/qt-player -B .build/qt-player -DCMAKE_BUILD_TYPE=Release
cmake --build .build/qt-player --parallel
.build/qt-player/player-qt
```

Open a local file with the empty window's **Open file** button, drop it on the window, or pass its path on the command line. Use **Open file** in the Episodes sidebar to switch folders. The sidebar lists readable media in the current folder in numeric order and skips subfolders. Drop a subtitle file onto an open video or use the captions menu.

| Action | Shortcut |
| --- | --- |
| Open file / show episodes | Ctrl+O / Ctrl+E (Command on macOS) |
| Previous / next file | P / N |
| Play or pause | Space |
| Skip 10 seconds / 5 seconds | Left or Right / Shift with Left or Right |
| Adjust volume / mute and restore | Up or Down / M |
| Cycle audio / subtitles including Off | A / S |
| Adjust subtitle / audio timing by 0.1 seconds | [ and ] / Shift with [ and ] |
| Fullscreen / restore | F / Escape |
| Picture in picture | Ctrl+Alt+P (Command+Option+P on macOS) |

The default rail follows the Swift controller dimensions. Below 538 logical pixels the timeline moves above the buttons. Below 398 pixels the utility controls move into **More**. In fullscreen the controls overlay the video and hide during playback after pointer inactivity.

Hover over the timeline during playback or while paused. An ≈ beside the time means the frame is catching up with the pointer. Click to seek. Play, pause, volume, seeks, track and timing changes, and previous or next file actions show brief feedback at the top left. Click outside **Episodes** to dismiss it. In PiP, drag the video to move the window or drag any edge or corner to resize it. Leaving PiP restores the previous window state.

The prototype keeps volume and resume positions in separate Qt settings. Track timing resets when opening another file. The shipping app's saved data is untouched.

On macOS the build dependencies are available with `brew install cmake qtdeclarative mpv ffmpeg`. Ubuntu needs `cmake g++ qt6-declarative-dev libqt6opengl6-dev libmpv-dev ffmpeg qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-templates qml6-module-qtqml-workerscript qml6-module-qtquick-window`. Install `qt6-wayland` for Wayland.

### Windows 11 ARM64 in UTM

Use an up-to-date MSYS2 CLANGARM64 shell from the repository root. The following commands build a native ARM64 executable and select the software renderer for this shell only.

```bash
pacman -S --needed mingw-w64-clang-aarch64-{clang,cmake,ninja,qt6-declarative,mpv,ffmpeg,mesa}
build=.build/qt-player
cmake -S prototypes/qt-player -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_PREFIX_PATH="$(cygpath -m /clangarm64)"
cmake --build "$build" --parallel 3
cp /clangarm64/bin/opengl32.dll "$build/opengl32sw.dll"
cp /clangarm64/bin/libgallium_wgl.dll "$build/"
export QT_OPENGL=software GALLIUM_DRIVER=llvmpipe QT_FORCE_STDERR_LOGGING=1
bash prototypes/qt-player/smoke.sh "$build/player-qt.exe" "$build/windows.png"
```

Run `"$build/player-qt.exe"` from the same shell to open a file. Keep `/clangarm64/bin` on PATH for Qt, libmpv and FFmpeg. This is a development build. It requires the MSYS2 runtime libraries and Qt modules installed above.

## Verify

```sh
prototypes/qt-player/smoke.sh .build/qt-player/player-qt /tmp/player-mac.png
# Linux with Xvfb
xvfb-run -a prototypes/qt-player/smoke.sh .build/qt-player/player-qt /tmp/player-x11.png
# Linux with Weston and access to the GPU render node
prototypes/qt-player/smoke-wayland.sh .build/qt-player/player-qt /tmp/player-wayland.png
```

The smoke scripts create two numbered H.264 files, two silent audio tracks, an SRT sidecar and a nested file that should stay out of the queue. The executable uses temporary settings, null audio output and Qt's offscreen scene renderer. Checks cover decoded pixels, subtitle rendering, track menu clicks, timing, volume and mute, skip distance, six controller widths, timeline previews, PiP, fullscreen state, folder navigation and resume. The capture path is optional. The Wayland script runs a private compositor and leaves the desktop alone.

## Checking each port against macOS

Start from the behavior in the Swift model and the assertions that exercise it. For example, to inventory playback feedback from the repository root, run

```sh
rg -n 'showIndicator\(|indicatorTimer|indicator = nil|showFeedback: false' Sources/PlayerPresentation
rg -n 'togglePause\(|model\.indicator|indicatorView\(|FloatingVideoIndicator' Sources/Player Sources/PlayerPresentation
rg -n 'Indicator|indicator\?' Sources/Player/PlayerApp.swift Sources/Player/*SmokeTest.swift
```

Trace each action from the rail, keyboard, PiP and system controls into the model. Check which automatic transitions deliberately stay silent. Compare both Swift renderers and carry the matching assertions into `Smoke.cpp`. Test replacement, dismissal, file changes and repeated input alongside the first visible result. Record unsupported paths separately.

| Swift reference | Qt checks and expected behavior |
| --- | --- |
| `PlayerModel.togglePause`, `finishPlayback` and `PlayerApp.runInteractionSmokeTest` | A user toggle shows **Paused** or **Playing** with the matching icon and no bar. Autoplay and the automatic pause at the end stay silent. Replay starts at zero. |
| `PlayerModel.showIndicator`, `open` and `ContentView.indicatorView` | One top-left card. Each action replaces the last and resets the 1.5-second timeout, including while paused. Opening another file clears it. Volume and seeks include a bar even at zero. |
| `PictureInPicture.FloatingVideoIndicator` | A compact single-line card sits 10 points from the left and 48 from the top, without a progress bar. |
| Track, delay and file actions in `PlayerModel` and tests in `PlayerApp.swift` | Check track number and label, subtitles off, signed offsets, destination file and folder boundaries. |

The headless Qt run invokes the Space shortcut's activation handler directly because the hidden window has no keyboard focus. It also clicks the actual transport and PiP buttons. OS media key dispatch, chapter detail, and feedback for features still absent from Qt (including bookmarks, clip editing, intro skipping and automatic quality changes) remain outside this coverage.

## What the prototype establishes

The same QML scene runs on Apple silicon, Ubuntu ARM64 and Windows ARM64. On the Mac and Ubuntu virgl device, libmpv renders into a Qt Quick OpenGL framebuffer. On Linux and Windows with Mesa llvmpipe or softpipe, libmpv renders in software and the same QML item uploads the frame to its texture. Qt and libmpv get frame updates via callbacks. FFmpeg decodes one thumbnail at a time, then picks up the latest hover position. The player caches up to 48 frames for the current file. A switch to Metal, Vulkan or Direct3D rendering would require another integration path. See [Qt's framebuffer documentation](https://doc.qt.io/qt-6/qquickframebufferobject.html).

The offscreen test checks thumbnail pixels during playback and simulates PiP drags through the geometry fallback. Wayland skips the absolute window position check. Native window-manager dragging, resizing, always-on-top behavior, pointer focus and transitions still need interactive verification. Startup time, dropped frames, power consumption, Windows packaging and hardware acceleration on physical PCs remain open. The prototype covers the playback interaction only. Product history migration, settings, and the production Swift model are outside this first experiment.

### Tested on December 12, 2026

| Platform | Measured path | Headless result |
| --- | --- | --- |
| Apple M4 Pro, Qt 6.12.1 | OpenGL 4.1 on Metal, H.264 decoding through VideoToolbox | 61/61 |
| Ubuntu 26.04.1 ARM64 in UTM, Qt 6.10.2, private Weston display | OpenGL 2.1 on virgl, CPU video decoding | 60/60 |
| Same guest, private Xvfb display | Mesa llvmpipe, libmpv software video rendering | 61/61 |
| Windows 11 Pro ARM64 in UTM, Qt 6.12.1 | Mesa 26.3.2 llvmpipe, libmpv software video rendering | 61/61 |

The Ubuntu VM exposed no hardware video decoder. Automatically probing hardware interop could crash the libmpv core thread on exit. The prototype skips that probe on the Linux renderers above. Warm Xvfb runs also exposed incomplete frames with the OpenGL video path on llvmpipe, which motivated the Linux software fallback.

In the Windows VM, Mesa initially selected D3D12 on the Microsoft Basic Render Driver. The process exited before the first playback assertion. Selecting llvmpipe explicitly passed all 13 initial checks with the same executable. This validates functional behavior under software rendering. Playback efficiency and hardware decoding need separate tests on physical Windows machines.

## Remaining migration work

The [macOS parity audit](PARITY.md) lists reproduced playback differences, missing workflows, settings, shortcuts and the desktop checks still needed for [issue #33](https://github.com/406labs/player/issues/33).

| Existing component | Next compatibility check |
| --- | --- |
| `PlayerCore/PlaybackHistory.swift` and `RecordStore.swift` | Import copies of history and playback records read-only. Compare resume, completed items, bookmarks, moved files and missing volumes with Swift. |
| `PlayerPresentation/PlayerModel.swift` and `PlaybackSettings.swift` | Match per-track preferences and sync, custom controller layouts, themed settings, automatic next episode and end-of-file behavior. |
| `PlayerCore` media services | Compare subtitle search and sync, intro detection, episode ordering, bookmarks and clip export on common fixtures. |
| `PlayerEngine` and `MPVBridge` | Compare frame delivery, hover latency, idle wakeups and decoding on physical machines against the shipping player. |
| `Player`, `PlayerGTK` and `PlatformEnvironment.swift` | Verify accessibility, keyboard focus, native PiP, media keys, file associations, credential storage, display sleep and packaging per desktop. |

For the history import, keep the original `History.json`, local `Playback` records, file attributes and preferences intact. The current Swift store prefers the local record keyed by volume and file identity, then checks file attributes including the older macOS name. A hash of the path alone cannot reproduce that behavior. Preserve unknown fields and opaque file bookmarks in the import copy. Verify a second import creates no duplicates and that the shipping app can reopen the originals before enabling migration writes.
