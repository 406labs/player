---
title: Linux Rendering Quality on llvmpipe - Plan
type: fix
date: 2026-12-12
topic: linux-llvmpipe-rendering-quality
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Linux Rendering Quality on llvmpipe - Plan

## Goal Capsule

- **Objective:** On Linux machines that render with Mesa's llvmpipe software driver, video plays without grid corruption or a near-black picture, whatever rendering quality the user chose, and Settings says why. This plan covers issue #30 only; the virtual-GPU fence hang (#27), ARM64 CI (#25) and a Mesa upstream report are not active scope.
- **Product authority:** the repository owner. Settings wording and layout follow the existing macOS-style Video rendering section.
- **Means:** a startup renderer probe in the Linux layer (KTD1) feeds a platform flag the shared model reads (KTD2), which forces Efficient and drives the Settings note (KTD3), checked by a resize case in the headless graphics check (KTD4).
- **Execution profile:** one pull request from a new branch created from `fix/linux-gles-video` (PR #32), targeting that branch while #32 is open and `main` once it merges; it closes #30. Linux only.
- **Stop conditions:** stop and ask if the fix needs edits under `Sources/Player` (macOS) or changes macOS behavior, if a needed GTK API is missing on GTK 4.14, or if the new resize case does not fail on the code before this change (R7).
- **Container checks:** use the local `player-ci:noble` image (CI packages plus Xvfb, Mesa, xdotool) and the `player-build` volume; never run apt inside the check containers.
- **Finishes and ships:** the implementing agent builds and tests in that image, opens the PR and checks CI. The owner verifies on the ARM64 VM and merges.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: Product Contract unchanged. The four Deferred-to-Planning questions are answered by KTD1 (detection), KTD2 (how the model learns), KTD4 (how the check judges the picture), and U2 (wording, chosen at implementation within R4); they were removed.

### Summary

When Player renders with llvmpipe, it uses the Efficient rendering profile even if the preference says High Quality or Automatic. The stored preference does not change. The subtitle under the quality control in Settings says that software rendering uses Efficient to avoid picture faults. The headless graphics check in CI gains a High Quality resize case that verifies the rendered picture is intact.

### Problem Frame

On llvmpipe, mpv's High Quality profile (`VideoRenderingProfile.highQuality` in `Sources/PlayerEngine/VideoRenderingQuality.swift`) corrupts the picture. The issue saw a grid of black lines and dark bands after resizing on Ubuntu 26.04 ARM64 with LLVM 22. A local investigation on Ubuntu 24.04 x86_64 (Mesa's llvmpipe under Xvfb, mpv 0.37 alone, without Player) reproduced a grid or near-black picture, here even without resizing. Automatic resolves to High Quality on AC power, so affected users hit it by default and can only escape by switching to Efficient by hand.

The investigation attributes the fault to llvmpipe, not Player or mpv:

| Same mpv 0.37, High Quality options | Picture |
|---|---|
| llvmpipe | Grid or near-black, before and after resizing |
| softpipe (Mesa's other software driver) | Correct |
| llvmpipe, each High Quality option alone | Correct |
| llvmpipe, High Quality without `correct-downscaling` | Still black |
| llvmpipe, other FBO formats (`rgba16`, `rgba32f`, `rgba8`) | Still broken; `rgb10_a2` only partly better |

Disabling `correct-downscaling` alone, as the issue suggested, does not fix it; combinations of the High Quality options break unpredictably. No real GPU has shown the fault.

### Key Decisions

- **Use the whole Efficient profile on llvmpipe, not a trimmed High Quality.** No single option is the culprit, so a partial profile would rest on an unproven combination. Governs R1. (session-settled: user-approved — chosen over disabling only `correct-downscaling`: the user asked to investigate before fixing, and the investigation showed that option alone leaves the picture black)
- **Only llvmpipe triggers it.** softpipe rendered correctly and no GPU report exists, so other renderers keep the user's profile. Governs R1, R3.
- **A note in the existing subtitle, not a disabled control.** The control and stored value stay as on macOS, and the subtitle explains the difference. Governs R4, R5. (session-settled: user-directed — chosen over applying Efficient silently or disabling High Quality and Automatic: keeps the macOS layout and the stored preference while staying honest about what plays)

### Requirements

**Rendering**

- R1. While Player renders with llvmpipe, it applies the Efficient profile whatever the rendering quality preference says.
- R2. The stored rendering quality preference is never changed by this; the same settings file on a machine with a real GPU keeps its chosen profile.
- R3. Machines that do not render with llvmpipe behave exactly as today, including Automatic switching with the power source.

**Settings**

- R4. When llvmpipe is in use, the subtitle under the Rendering quality control adds one sentence saying software rendering uses Efficient to avoid picture faults; otherwise the subtitle is unchanged.
- R5. The note is correct from the first time Settings is opened in a session, not only after a video has been played.

**Regression coverage**

- R6. The headless graphics check runs a case with the High Quality preference on llvmpipe, resizes the window during playback, and fails when the rendered picture shows the grid or near-black fault.
- R7. That case fails against the code before this change and passes after it.

### Acceptance Examples

- AE1. **Covers R1, R6.** Given llvmpipe and the High Quality preference, when the user plays a 1080p video and maximizes and restores the window, the picture stays intact.
- AE2. **Covers R1, R3.** Given llvmpipe and Automatic on AC power, playback uses Efficient; given a real GPU and Automatic on AC power, playback uses High Quality as today.
- AE3. **Covers R2.** Given High Quality chosen on an llvmpipe machine, when the same settings are used on a machine with a real GPU, High Quality applies there.
- AE4. **Covers R4, R5.** Given llvmpipe, when the user opens Settings before playing anything, the quality subtitle includes the software-rendering sentence; on a real GPU it does not.

### Scope Boundaries

- macOS code (`Sources/Player`) and the macOS Settings are untouched.
- Other software renderers (softpipe, zink on software) keep the user's profile.
- No change to the Efficient or High Quality option sets themselves.
- Reporting the llvmpipe fault to Mesa upstream: deferred; the local reproduction can seed a separate report.
- Resize faults on real GPUs: not observed; a report would reopen scope.

### Dependencies / Assumptions

- The headless check and its llvmpipe environment from PR #32 (`scripts/test-linux-graphics.sh`) are available on the base branch.
- llvmpipe identifies itself in the OpenGL renderer string as `llvmpipe`, as in the issue's `llvmpipe (LLVM 22.1.2, 128 bits)`.

### Sources / Research

- Issue #30: reproduction, the `correct-downscaling` isolation, environment and validation asks.
- `Sources/PlayerEngine/VideoRenderingQuality.swift`: `VideoRenderingQuality.resolved(isOnACPower:)` and `VideoRenderingProfile.mpvOptions`.
- `Sources/PlayerPresentation/PlayerModel.swift`: `applyRenderingQuality` applies the resolved profile.
- `Sources/PlayerGTK/SettingsDialog.swift`: `SettingsText.qualityDetail` feeds the Rendering quality subtitle.
- `Sources/Player/PlayerPreferences.swift`: macOS shows the same picker with `VideoRenderingQuality.detail` below it, with no software-renderer handling.
- Local reproduction scripts (machine-local, best effort): `/tmp/claude-1000/s/351294690139/scratchpad/mpv-repro*.sh`, run in a `player-ci:noble` image (`swift:6.2-noble` plus the CI packages, Xvfb, Mesa, xdotool, x11-apps, mpv). They generate a 1080p noise clip, run mpv under Xvfb with `LIBGL_ALWAYS_SOFTWARE=1`, resize with `xdotool`, and measure dark pixels in an `xwd` capture.
- [mpv-player/mpv#13998](https://github.com/mpv-player/mpv/issues/13998): similar resize-triggered grid, corroborating only.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **Probe the renderer once at startup from the display's own GL context.** When the Linux environment is built (after GTK has a display), create a context with `gdk_display_create_gl_context`, realize it, make it current, read `GL_RENDERER` through libepoxy, then clear it. `llvmpipe` anywhere in the string (case-insensitive) means software rendering. Any failure (no GL, realize error) counts as not llvmpipe. This answers R5 before any video plays, and the video area uses the same driver. Instantiates R1, R3, R5.
- KTD2. **A platform flag on `PlatformEnvironment`, false by default.** Add one stored property (name chosen at implementation, e.g. `softwareRendering`) with a default of `false`; macOS never sets it, so its behavior is unchanged without edits under `Sources/Player`. `PlayerModel.applyRenderingQuality` uses `.efficient` when the flag is set and the existing `resolved(isOnACPower:)` otherwise; `powerSourceChanged` skips the High Quality / Efficient indicator when the flag is set, because the profile does not change. The stored `videoRenderingQuality` is never written. Instantiates R1, R2, R3.
- KTD3. **The Settings subtitle reads the same flag.** `SettingsText.qualityDetail` takes the flag and appends one sentence when it is set; `SettingsDialog` receives the flag from `MainWindow`, which has the environment. Instantiates R4, R5.
- KTD4. **The check measures the app's own frames after real X resizes.** Under `PLAYER_RENDER_PROBE`, after each render whose size differs from the last reported one, the video area reads the frame back and prints `Player: frame <w>x<h> dark <percent>%`, with a new `MPVBridge` helper that samples a grid of pixels (only when the probe is on). The new graphics-check case writes High Quality into the isolated settings, plays a 1080p gray-noise clip, resizes the window several times with `xdotool`, and fails when any reported frame after a resize is more than 10% dark. Measuring in-app avoids judging the X server's compositing instead of the app's rendering. Instantiates R6, R7.

### Assumptions

- The investigation's mpv-only reproduction carries over to Player's `GtkGLArea` path on Xvfb (the issue reproduced it in Player on a VM). U1 proves or disproves this first.
- The gray-noise clip has no naturally dark area, so a 10% dark threshold separates a correct frame (about 2% in the investigation) from the fault (above 80%).
- swift-corelibs `UserDefaults.standard` stores the Linux settings under the isolated `HOME` / `XDG_CONFIG_HOME`, so the check can seed High Quality there. The exact file and key are found at implementation by writing the preference once in the image.

### Risks

| Risk | Mitigation |
|---|---|
| The resize case does not reproduce the fault on Player before the fix (R7) | U1 runs first on the unchanged code; if it passes, stop per the Goal Capsule and report with the measured percentages. |
| The startup probe costs time or fails noisily on machines with broken GL | One small context, created once; any error is treated as "not llvmpipe" with nothing printed outside the probe. |
| A GPU-backed machine reports a renderer string containing `llvmpipe` (e.g. a VM fallback) | That machine really renders on llvmpipe, so Efficient is the correct outcome. |

---

## Implementation Units

### U1. High Quality resize case in the graphics check

**Goal:** a headless case that reproduces the #30 picture fault in Player and fails on it.

**Requirements:** R6, R7, KTD4.

**Dependencies:** none. Built first so it can be seen failing on the current code.

**Files:**
- `scripts/test-linux-graphics.sh` (new case and fixtures)
- `Sources/MPVBridge/MPVBridge.c`, `Sources/MPVBridge/include/MPVBridge.h` (dark-fraction helper)
- `Sources/PlayerGTK/VideoArea.swift` (probe line after a size change)
- `.github/workflows/ci.yml` (add `xdotool` to the Linux apt list)

**Approach:**
1. Add the bridge helper that reads back a sparse grid of the bound framebuffer and returns the percentage of dark pixels.
2. In `VideoArea.render`, when the probe is on and the render size differs from the last reported size, call the helper and print the KTD4 line.
3. In the script, generate a 1080p gray-noise clip, seed High Quality in the case's isolated settings, start Player, wait for `rendered video`, then resize the window with `xdotool` (for example 960x508, 1285x523, back) and wait for a frame line at each size.
4. Fail the case when a post-resize frame line is above 10% dark or missing, with the existing abort and exit checks.

**Execution note:** run the new case against the code before U2 and U3 and record the dark percentages; the case must fail there (R7).

**Patterns to follow:** existing `run_case` structure and `RenderProbe.log`; `player_frame_has_content` in `MPVBridge.c`.

**Test scenarios:**
- Covers AE1. llvmpipe, High Quality, 1080p gray noise, resized three times: every post-resize frame is at most 10% dark (after the fix).
- Before the fix: at least one post-resize frame is above 10% dark, and the case fails.
- The five existing cases still pass.

**Verification:** the case fails on the unchanged code and passes after U2.

### U2. Use Efficient on llvmpipe and say so in Settings

**Goal:** Player applies Efficient while rendering on llvmpipe, keeps the stored preference, and explains it in Settings.

**Requirements:** R1, R2, R3, R4, R5; KTD1, KTD2, KTD3. The whole-profile choice follows the Key Decision that governs R1, and the note follows the one that governs R4 and R5.

**Dependencies:** U1.

**Files:**
- `Sources/PlayerPresentation/PlatformEnvironment.swift` (flag, default false)
- `Sources/PlayerPresentation/PlayerModel.swift` (`applyRenderingQuality`, `powerSourceChanged`)
- `Sources/PlayerGTK/LinuxEnvironment.swift` (set the flag from the probe)
- `Sources/PlayerGTK/SoftwareRenderer.swift` (new: the KTD1 probe)
- `Sources/PlayerGTK/SettingsDialog.swift`, `Sources/PlayerGTK/MainWindow.swift` (subtitle note)
- `Tests/PlayerPresentationTests/PlayerModelTests.swift` (model tests)
- `Tests/PlayerGTKTests/SettingsDialogTests.swift` (Settings text), `Tests/PlayerGTKTests/LinuxEnvironmentTests.swift` (renderer-string test)

**Approach:**
1. Add the flag to `PlatformEnvironment` with a default of `false`.
2. In `PlayerModel`, resolve `.efficient` when the flag is set; skip the power-change indicator then.
3. Write the probe in `SoftwareRenderer.swift`; keep the string test (`llvmpipe`, case-insensitive) as a separate pure function so it is unit-testable.
4. Set the flag in `LinuxEnvironment.make`, and pass it to `SettingsDialog` so `SettingsText.qualityDetail` appends the note.

**Patterns to follow:** `PlatformEnvironment`'s defaulted services; `FakePlaybackEngine.renderingQuality` in existing `PlayerModel` tests; `SettingsText` tests in `Tests/PlayerGTKTests`.

**Test scenarios:**
- Covers AE2. Flag set, preference High Quality: the engine receives `.efficient`.
- Covers AE2. Flag set, preference Automatic, power switches from battery to AC: the engine stays on `.efficient` and no indicator is shown.
- Covers AE2. Flag unset, Automatic on AC: `.highQuality`, and the indicator behavior is unchanged.
- Covers AE3. Flag set: the stored `videoRenderingQuality` is unchanged after applying.
- Renderer strings: `llvmpipe (LLVM 22.1.2, 128 bits)` and `LLVMPIPE` count; `softpipe`, `Mesa Intel(R) UHD Graphics`, `AMD Radeon`, and an empty string do not.
- Covers AE4. `SettingsText.qualityDetail` with the flag set appends the sentence for every quality value; without it, the text equals `VideoRenderingQuality.detail`.

**Verification:** U1's resize case passes; the new unit tests pass; the existing graphics cases still pass.

---

## Verification Contract

| Check | Command or action | Proves |
|---|---|---|
| Linux tests in the image | `player-ci:noble` with the `player-build` volume (cleaned for the final run), `scripts/build-linux.sh debug`, `scripts/test-linux.sh`, `scripts/test-linux-graphics.sh` | R1–R7 on GTK 4.14 and llvmpipe |
| Regression proof | The new resize case against the code before U2 | R7 |
| CI | Linux job green (with `xdotool` added), macOS jobs green | R6; macOS unchanged |
| Manual (owner, ARM64 VM) | High Quality or Automatic, maximize/restore and fullscreen during playback; Settings shows the note before any video | AE1, AE4 on the issue's machine |

---

## Definition of Done

- R1–R7 are met, and AE1–AE4 hold.
- The resize case was seen failing before U2 and passes after, in the image and in CI.
- The Linux suite and macOS CI pass, with no edits under `Sources/Player`.
- The owner's manual check on the ARM64 VM passes.
- No experimental or abandoned code from approaches that did not pan out remains in the diff.
