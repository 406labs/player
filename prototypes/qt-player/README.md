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

The smoke scripts create a short H.264 clip with red above blue and an SRT sidecar. The executable uses temporary settings and Qt's offscreen scene renderer. Tests check decoded pixels and orientation, subtitle glyphs appearing and disappearing, pause and seek, hover previews and seeking through QML pointer events, PiP resizing and restoration, fullscreen state, and resume on reopen. The capture path is optional. The Wayland script runs a private compositor and leaves the desktop alone.

## What the prototype establishes

The same QML scene runs on Apple silicon, Ubuntu ARM64 and Windows ARM64. On the Mac, the Ubuntu virgl device and Windows, libmpv renders into a Qt Quick OpenGL framebuffer. On Linux with Mesa llvmpipe or softpipe, libmpv renders in software and the same QML item uploads the frame to its texture. Qt and libmpv get frame updates via callbacks. FFmpeg runs separately on hover to decode one thumbnail at a time. This is an OpenGL-specific integration. A switch to Metal, Vulkan or Direct3D rendering would require another integration path. See [Qt's framebuffer documentation](https://doc.qt.io/qt-6/qquickframebufferobject.html).

The offscreen test exercises the floating-window flag and geometry. Actual always-on-top behavior, pointer focus, window-manager transitions, startup time, dropped frames and power consumption need separate desktop measurements. Windows packaging and hardware acceleration on physical PCs remain open. The prototype covers the playback interaction only. Product history migration, settings, and the production Swift model are outside this first experiment.

### Tested on December 12, 2026

| Platform | Measured path | Headless result |
| --- | --- | --- |
| Apple M4 Pro, Qt 6.12.1 | OpenGL 4.1 on Metal, H.264 decoding through VideoToolbox | Passed |
| Ubuntu 26.04.1 ARM64 in UTM, Qt 6.10.2, private Weston display | OpenGL 2.1 on virgl, CPU video decoding | Three consecutive passes, including process exit |
| Same guest, private Xvfb display | Mesa llvmpipe, libmpv software video rendering | Three consecutive passes, including process exit |
| Windows 11 Pro ARM64 in UTM, Qt 6.12.1 | Mesa 26.3.2 llvmpipe, OpenGL 4.6, CPU video decoding | Three consecutive passes, including process exit |

The Ubuntu VM exposed no hardware video decoder. Automatically probing hardware interop could crash the libmpv core thread on exit. The prototype skips that probe on the Linux renderers above. Warm Xvfb runs also exposed incomplete frames with the OpenGL video path on llvmpipe, which motivated the Linux software fallback.

In the Windows VM, Mesa initially selected D3D12 on the Microsoft Basic Render Driver. The process exited before the first playback assertion. Selecting llvmpipe explicitly passed all 13 checks with the same executable. This validates functional behavior under software rendering. Playback efficiency and hardware decoding need separate tests on physical Windows machines.
