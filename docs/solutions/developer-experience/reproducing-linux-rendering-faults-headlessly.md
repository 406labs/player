---
title: Reproducing and attributing Linux rendering faults headlessly with Xvfb and Mesa
date: 2026-12-12
category: developer-experience
module: PlayerGTK
problem_type: developer_experience
component: tooling
severity: medium
applies_when:
  - A Linux video rendering fault is reported on a VM or software renderer, and you have no access to that machine
  - You need to tell whether a picture fault belongs to Player, mpv, or Mesa before choosing a fix
  - You are adding a case to scripts/test-linux-graphics.sh
retire_when: "Mesa's llvmpipe renders mpv 0.37's High Quality options (lanczos/hermite with sigmoid, linear and correct downscaling) without a grid. Check: run mpv alone under Xvfb with LIBGL_ALWAYS_SOFTWARE=1 and those options, resize the window several times, and capture it."
tags: [linux, gtk, mesa, llvmpipe, softpipe, xvfb, mpv, opengl, gles, gdk-debug, headless, rendering]
---

# Reproducing and attributing Linux rendering faults headlessly with Xvfb and Mesa

## Context

Issues #26 (abort without desktop OpenGL 3.2) and #30 (grid corruption with High Quality) were both reported from an ARM64 UTM VM nobody else could reach. Both were reproduced on an x86_64 Docker container running Ubuntu 24.04 with Xvfb and Mesa's software drivers. #30 was then attributed to llvmpipe by comparing drivers. Several traps along the way produced false passes and false failures; they are recorded here because the code and scripts only show the end state. The fixes are in PRs #32 and #34, pending merge at the time of writing.

## Guidance

**Attribute before fixing: run mpv alone, then switch drivers.** Reproduce with the `mpv` player directly (`--vo=gpu --gpu-api=opengl --gpu-context=x11egl`, same options as the Player profile) under Xvfb with `LIBGL_ALWAYS_SOFTWARE=1`. If mpv alone shows the fault, Player is not the cause. Then rerun with `GALLIUM_DRIVER=softpipe`: for #30, the same mpv and options were correct on softpipe and broken on llvmpipe, which put the fault in llvmpipe.

**Isolate options as combinations, not one at a time.** For #30, every High Quality option alone rendered correctly, and High Quality without `correct-downscaling` was still black. The issue's suggestion of turning off only that option would not have fixed it. Changing `--fbo-format` (`rgba16`, `rgba32f`, `rgba8`) did not fix it either; `rgb10_a2` only partly helped. That is why the fix swaps the whole profile: `Sources/PlayerGTK/SoftwareRenderer.swift` detects llvmpipe, and `PlayerModel.applyRenderingQuality` then applies Efficient.

**Force each OpenGL mode with GTK 4.14's `GDK_DEBUG` keys.** Ubuntu 24.04 ships GTK 4.14, which recognizes `gl-disable` (no OpenGL), `gl-disable-gl` (OpenGL ES only), `gl-disable-gles` and `gl-prefer-gl`. Newer GTK moved some of these to `GDK_DISABLE`; check the library before relying on a key:

```bash
strings /usr/lib/*/libgtk-4.so.1 | grep -E '^gl-'
```

**Know which API Player actually ran on.** Since #32, GTK chooses between desktop OpenGL and OpenGL ES. Under Xvfb with llvmpipe it picks OpenGL ES by default, while the mpv CLI uses desktop GL. The probe line `Player: renderer ready (gl|gles)` says which; use `GDK_DEBUG=gl-prefer-gl` to compare both. The #30 grid appeared on both.

**Seed Player's settings through the real file.** On Linux, swift-corelibs `UserDefaults.standard` reads `$XDG_CONFIG_HOME/Player.plist` (the executable's name). Playback settings live in the `playbackPreferences` dictionary (`Sources/PlayerPresentation/PlaybackSettings.swift`), not `playback`. With the wrong key, Player silently stays on the default `efficient`, and a High Quality case passes without testing anything. Confirm the profile really applied before trusting a pass.

**Measure the app's frames, and only the middle.** Screenshots of the Xvfb root measure compositing, not the frame mpv drew. The render probe (`PLAYER_RENDER_PROBE=1`) reports darkness of the frame mpv rendered. Measure only the middle of the frame: when the window is wider or taller than 16:9, letterbox and pillarbox bars are black by design. A 1290x518 window showed about 28% "dark" from pillarbox bars alone.

**Resize many times.** The #30 grid comes and goes with the size. Four resizes passed sometimes on unfixed code; eight different sizes (including the issue's 960x508 and 1285x523) reproduced it in every repeat, with frames up to 100% dark. A bright gray-noise clip has no dark pixels of its own, so a 2% threshold separates the fault from a correct frame.

**Mind the container plumbing.** On this host Docker cannot see paths under `/tmp/claude-*`: `docker build` and bind mounts fail with "not found". Pipe the Dockerfile on stdin (`docker build -t player-ci:noble - < Dockerfile`), feed scripts with `bash -s < script`, and pass `-nostdin` to `ffmpeg` so it does not swallow the script. Build an image with the CI packages, Xvfb, Mesa, xdotool, x11-apps and mpv once, and keep `.build` in a named volume, rather than running apt for every check (auto memory [claude]).

## Why This Matters

Each trap gives a confident wrong answer. A missing settings key, letterbox bars, or too few resizes turn into a false pass or a false failure. Attributing the fault to Player instead of the driver leads to a fix that cannot work, such as disabling one option. The investigation for #30 took several rounds to get past these. The comparisons above are the shortest path to a trustworthy reproduction.

## When to Apply

- Before fixing any Linux rendering report that comes from a VM, a software renderer, or hardware you cannot access.
- When a case in `scripts/test-linux-graphics.sh` passes or fails in a way you did not expect.
- When planning the investigation of #27 (playback freeze in the virtual-GPU fence wait). That fault needs virtio/virgl, which these software drivers do not reproduce.

## Examples

Attributing #30, with mpv 0.37 under Xvfb and High Quality options:

| Setup | Dark share of the video area |
|---|---|
| llvmpipe, desktop GL | 96-100% (grid or black) |
| softpipe (`GALLIUM_DRIVER=softpipe`) | about 2% (correct) |
| llvmpipe, each option alone | about 2% (correct) |
| Player on llvmpipe, Efficient forced (after #34) | 0% |

## Related

- `scripts/test-linux-graphics.sh` (the headless check these lessons shaped)
- `docs/plans/2026-12-12-1003-fix-linux-gles-video-plan.md` and `docs/plans/2026-12-12-1119-fix-linux-llvmpipe-rendering-quality-plan.md`
- Issues #26, #27, #30; PRs #32, #34
