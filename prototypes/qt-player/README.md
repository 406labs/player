# Qt desktop playback prototype

This standalone C++ and QML executable exercises the shared desktop UI proposed in [Player issue #33](https://github.com/406labs/player/issues/33). It mirrors the compact transport rail and Mineral colors and keeps libmpv in-process. The shipping Swift applications and their history stores are independent. The prototype saves resume positions in its own Qt settings.

## Try it

From the repository root, with CMake, a C++17 compiler, Qt 6 Quick, OpenGL and Widgets development files, libmpv (mpv 0.38 or later), and FFmpeg on PATH:

```sh
cmake -S prototypes/qt-player -B .build/qt-player -DCMAKE_BUILD_TYPE=Release
cmake --build .build/qt-player --parallel
.build/qt-player/player-qt
```

Open a local video with the folder button or pass its path on the command line. Space pauses, the arrow keys seek five seconds, and hovering or clicking the timeline previews or seeks. The CC menu loads an external subtitle file and toggles visibility. F toggles fullscreen and Escape restores the window. PiP switches the same playback session into a resizable compact window and requests an always-on-top hint.

On macOS the build dependencies are available with `brew install cmake qtdeclarative mpv ffmpeg`. Ubuntu needs `cmake g++ qt6-declarative-dev libqt6opengl6-dev libmpv-dev ffmpeg qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-templates qml6-module-qtqml-workerscript qml6-module-qtquick-window`. Install `qt6-wayland` for Wayland.

## Verify

```sh
prototypes/qt-player/smoke.sh .build/qt-player/player-qt /tmp/player-mac.png
# Linux with Xvfb
xvfb-run -a prototypes/qt-player/smoke.sh .build/qt-player/player-qt /tmp/player-x11.png
# Linux with Weston and access to the GPU render node
prototypes/qt-player/smoke-wayland.sh .build/qt-player/player-qt /tmp/player-wayland.png
```

The smoke scripts create a short H.264 clip with red above blue and an SRT sidecar. The executable uses temporary settings and Qt's offscreen scene renderer. Tests check decoded pixels and orientation, subtitle glyphs appearing and disappearing, pause and seek, hover previews and seeking through QML pointer events, PiP resizing and restoration, fullscreen state, and resume on reopen. The capture path is optional. The Wayland script runs a private compositor and leaves the desktop alone.

## What the prototype establishes

The same QML scene runs on Apple silicon and Ubuntu ARM64. On the Mac and the UTM virgl device, libmpv renders into a Qt Quick OpenGL framebuffer. On Mesa llvmpipe and softpipe, libmpv renders in software and the same QML item uploads the frame to its texture. Qt and libmpv get frame updates via callbacks. FFmpeg runs separately on hover to decode one thumbnail at a time. This is an OpenGL-specific integration. A switch to Metal, Vulkan or Direct3D rendering would require another integration path. See [Qt's framebuffer documentation](https://doc.qt.io/qt-6/qquickframebufferobject.html).

The offscreen test exercises the floating-window flag and geometry. Actual always-on-top behavior, pointer focus, window-manager transitions, startup time, dropped frames and power consumption need separate desktop measurements. Windows packaging and rendering also remain open. The prototype covers the playback interaction only. Product history migration, settings, and the production Swift model are outside this first experiment.

### Tested on December 12, 2026

| Platform | Measured path | Headless result |
| --- | --- | --- |
| Apple M4 Pro, Qt 6.12.1 | OpenGL 4.1 on Metal, H.264 decoding through VideoToolbox | Passed |
| Ubuntu 26.04.1 ARM64 in UTM, Qt 6.10.2, private Weston display | OpenGL 2.1 on virgl, CPU video decoding | Three consecutive passes, including process exit |
| Same guest, private Xvfb display | Mesa llvmpipe, libmpv software video rendering | Three consecutive passes, including process exit |

The VM exposed no hardware video decoder. Automatically probing hardware interop could crash the libmpv core thread on exit. The prototype skips that probe on virtual/software renderers. Warm Xvfb runs also exposed incomplete frames with the OpenGL video path on llvmpipe, which motivated the software fallback. These runs establish functional behavior on these devices. They do not measure battery life or desktop compositor policy.
