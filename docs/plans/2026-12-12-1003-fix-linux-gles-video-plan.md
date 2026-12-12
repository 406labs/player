---
title: Linux Video on OpenGL ES Drivers - Plan
type: fix
date: 2026-12-12
topic: linux-gles-video
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Linux Video on OpenGL ES Drivers - Plan

## Goal Capsule

- **Objective:** On Linux machines whose graphics driver offers OpenGL ES but not desktop OpenGL 3.2, Player plays video and audio files normally, and no graphics failure aborts the app. This plan covers issue #26 only; the resize grid (#30), the virtual-GPU fence hang (#27) and ARM64 CI (#25) are not active scope.
- **Product authority:** the repository owner. Error wording and layout stay as they are today.
- **Means:** the video area accepts desktop OpenGL or OpenGL ES (KTD1), and graphics errors are shown on a deferred, non-destructive error page (KTD2, KTD3), proven by a headless check in Linux CI (KTD4).
- **Execution profile:** one pull request from a new branch created from `feat/linux-settings` (PR #24), targeting that branch while #24 is open, and closing #26. Linux only.
- **Stop conditions:** stop and ask if the fix needs edits under `Sources/Player` (macOS), if a needed GTK or libadwaita API is missing on Ubuntu 24.04 (GTK 4.14, libadwaita 1.5), or if the headless check cannot reproduce a failure on the current code (R9).
- **Finishes and ships:** the implementing agent builds and tests in the `swift:6.2-noble` container, opens the PR and checks CI. The owner runs the manual check in the Verification Contract and merges.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: Product Contract unchanged. The three Deferred-to-Planning questions are answered by KTD4 (how each graphics mode is forced), the Execution profile (branch) and KTD1 (versions), and were removed.

### Summary

The Linux video area renders with whichever OpenGL flavor the system provides, desktop or ES. When neither is available, the player page shows the existing "Video Can't Be Shown" error without aborting. A headless regression in Linux CI covers all three graphics situations.

### Problem Frame

Player requires desktop OpenGL 3.2 for its video area (`Sources/PlayerGTK/VideoArea.swift`). Drivers that offer OpenGL ES 3.0 but only desktop OpenGL 2.1, such as the virtio GPU in an ARM64 UTM VM, fail context creation. The error handler then replaces the player page's content while GTK is still realizing and mapping it (`showVideoError` in `Sources/PlayerGTK/MainWindow.swift`), which trips `gtk_widget_real_map: assertion failed` and aborts the process.

Because the shared model loads no file until the video renderer is ready (`loadPendingMedia` in `Sources/PlayerPresentation/PlayerModel.swift`), audio-only files fail the same way. On these machines nothing can be played at all.

### Key Decisions

- **No playback when no OpenGL is available, audio included.** Playing audio without a renderer would change the shared loading rule and fits the audio-only presentation work in #28. Governs R4. (session-settled: user-directed — chosen over playing audio files without a renderer: keeps #26 to the crash and leaves audio-without-graphics for later with #28)
- **Build the fix here rather than wait for the unpublished local fix mentioned in #26.** No branch in the repository carries it. (session-settled: user-directed — chosen over asking the issue author to publish theirs first: avoids blocking on unpublished work)
- **OpenGL ES quality is best effort.** If a High Quality rendering option is unsupported on OpenGL ES, playback uses what mpv supports there, with no new warning. Governs R2.

### Requirements

**Graphics negotiation**

- R1. The video area accepts either desktop OpenGL or OpenGL ES, at whatever versions mpv's renderer needs, and lets GTK choose the one the system provides.
- R2. On a driver that offers only OpenGL ES (at the version R1 requires), video files show picture and play with sound, and audio-only files play.
- R3. Machines that render with desktop OpenGL today, on X11 or Wayland, keep rendering as before.

**Failure handling**

- R4. When no usable OpenGL context can be created, the player page shows the existing "Video Can't Be Shown" error with "Back to History", and no file plays.
- R5. A graphics error never aborts the process. It is shown only after GTK has finished realizing and mapping the player page.
- R6. The video and control widgets stay alive beneath the error, so callbacks and bindings that refer to them never touch destroyed widgets.
- R7. After the error, "Back to History" returns to history, and opening another file goes through the same path again without crashing.

**Regression coverage**

- R8. A headless graphics regression runs in Linux CI on the Ubuntu 24.04 x86_64 baseline for three modes: desktop OpenGL, OpenGL ES only, and no OpenGL.
- R9. The regression fails against the current code in at least the OpenGL-ES-only or no-OpenGL mode, and passes with the fix in all three.

### Acceptance Examples

- AE1. **Covers R1, R2.** Given a driver with OpenGL ES 3.0 and desktop OpenGL 2.1 only, when the user opens an MP4, the video shows picture and plays with sound.
- AE2. **Covers R2.** Given the same driver, when the user opens an MP3, it plays.
- AE3. **Covers R4, R5, R6.** Given no usable OpenGL at all, when the user opens an MP4 or an MP3, the error page appears, nothing plays, and the process keeps running.
- AE4. **Covers R7.** From AE3, when the user chooses "Back to History" and opens another file, the error appears again and the app does not crash.
- AE5. **Covers R3.** Given a desktop OpenGL 3.2 driver, playback, rendering quality options and the render probe behave as before.

### Scope Boundaries

- Playing audio without any OpenGL context, and an audio-only presentation: deferred, with #28.
- Grid corruption on resize with corrected downscaling (#30).
- Playback freeze in the UTM virtual-GPU fence wait (#27).
- ARM64 CI builds and AppImages (#25). Until it lands, the new regression runs on x86_64 only.
- macOS code (`Sources/Player`) is untouched.
- No change to the error page's wording or layout.
- Considered and not built: a user-facing setting to force OpenGL ES or desktop OpenGL. GTK's own choice plus `GDK_DEBUG` already covers diagnosis; a report of GTK picking a broken API on real hardware would change this.

### Dependencies / Assumptions

- GTK 4.14 and libadwaita 1.5 on Ubuntu 24.04 are the baseline; every API the fix uses must exist there.
- mpv's OpenGL renderer works on OpenGL ES 3.0 contexts. Unverified for every High Quality option; see the Key Decision on best-effort quality.

### Sources / Research

- Issue #26: reproduction, the described fix shape and acceptance criteria.
- `Sources/PlayerGTK/VideoArea.swift`: `gtk_gl_area_set_allowed_apis(area, GDK_GL_API_GL)` and `gtk_gl_area_set_required_version(area, 3, 2)` in `init`; errors reported synchronously from `realize`.
- `Sources/PlayerGTK/MainWindow.swift`: `buildPlayerPage` builds the page (`EpisodeSidebar` wrapping the overlay, set as the `AdwToolbarView` content); `showVideoError` replaces that content with an `AdwStatusPage`.
- `Sources/PlayerPresentation/PlayerModel.swift`: `loadPendingMedia` waits for `engine.rendererReady`.
- `docs/plans/2026-12-07-1416-feat-linux-port-plan.md` KTD9 and U-unit for `VideoArea`: the original choice of desktop GL 3.2 core with ES disallowed, following Celluloid; no stated reason beyond the pattern.
- GTK 4.14.5 in `swift:6.2-noble` recognizes the `GDK_DEBUG` keys `gl-disable`, `gl-disable-gl`, `gl-disable-gles` and `gl-prefer-gl` (checked in the library's strings).

---

## Planning Contract

### Key Technical Decisions

- KTD1. **Allow both APIs and drop the fixed version request.** The video area allows `GDK_GL_API_GL | GDK_GL_API_GLES` and no longer calls `gtk_gl_area_set_required_version(3, 2)`, so GDK applies its own per-API minimums. A shared 3.2 request would also demand OpenGL ES 3.2 and reject the ES 3.0 drivers this fix targets. mpv detects GL versus GLES from the current context, and libepoxy dispatches both; the symbol resolver already uses EGL whenever an EGL context is current. Instantiates R1, R2, R3.
- KTD2. **Report errors from the next main-loop turn.** `VideoArea` hands both realize failures (GDK context error, mpv renderer error) to `onError` through `GLibScheduler.shared.perform`, never synchronously inside `realize`. The idle source runs after the frame clock's layout and map pass returns, which is the point R5 requires. Instantiates R5.
- KTD3. **Swap pages in a `GtkStack`, never replace the toolbar content.** The player page content becomes a stack with two children: the existing `EpisodeSidebar` content and the error status page, built once. An error makes the status page the visible child; the player widgets stay parented and alive (R6), and hidden controls cannot be clicked. When the user leaves the player page (`showPlayer(false)`), the stack returns to the player child, so the next file maps and realizes the video area again and reaches the same path (R7). Opening a file while the error is already showing leaves it showing, since nothing can render. Instantiates R4, R6, R7.
- KTD4. **Headless check runs the real app under Xvfb with Mesa's software driver.** A new script builds a short generated clip and an MP3 with `ffmpeg`, then runs the built `Player` once per mode under `xvfb-run` with `GDK_BACKEND=x11`, `LIBGL_ALWAYS_SOFTWARE=1`, isolated XDG directories and `PLAYER_RENDER_PROBE=1`. Modes are forced with `GDK_DEBUG`: none for desktop OpenGL, `gl-disable-gl` for OpenGL ES only, `gl-disable` for no OpenGL. It passes on stderr probe lines plus a clean exit after `SIGTERM`; an abort (exit 134 or a `Gtk:ERROR` line) fails it. Instantiates R8, R9.
- KTD5. **Two new probe lines, only under `PLAYER_RENDER_PROBE`.** On renderer creation `VideoArea` prints `Player: renderer ready (<gl|gles>)` from `gdk_gl_context_get_api`, and when the error page becomes visible `MainWindow` prints `Player: video error`. Without the variable, output is unchanged. They let KTD4 prove that the ES mode really ran on OpenGL ES and that the no-GL mode reached the error page. Instantiates R8.

### High-Level Technical Design

Directional sketch of the realize and error path after the change:

```mermaid
flowchart TB
  A[Player page pushed] --> B[GTK maps page, realizes GtkGLArea]
  B --> C{GL context created? GL or GLES}
  C -->|yes| D[Create mpv renderer]
  D --> E{Renderer ok?}
  E -->|yes| F[rendererReady: pending file loads, video or audio plays]
  E -->|no| G[Schedule onError on next idle]
  C -->|no| G
  G --> H[Map pass finishes]
  H --> I[Stack shows error page; player widgets stay alive]
  I --> J[Back to History: stack returns to player child]
  J --> A
```

### Assumptions

- GDK's default minimums on GTK 4.14 (desktop GL 3.2 core or a legacy fallback, OpenGL ES 2.0 or later) are enough for mpv; the desktop-mode check confirms the desktop side.
- Hidden `GtkStack` children are not mapped, so the video area is realized again only after the stack returns to the player child; the AE4 manual check confirms the retry.
- On machines where GTK prefers OpenGL ES, the video area may now render on ES instead of desktop GL. Accepted: GTK chooses, and R3 is judged by rendering, not by API.

### Risks

| Risk | Mitigation |
|---|---|
| The headless check does not reproduce the abort on the current code (R9) | U1 runs first against the unchanged code. If neither ES-only nor no-GL mode fails, stop per the Goal Capsule and report, rather than shipping a check that proves nothing. |
| Dropping the version request gives an old desktop-GL context that mpv renders poorly | Desktop mode in the check requires rendered video; AE5 manual check on the owner's GNOME machine. |
| Xvfb, Mesa or GTK prints warnings that look like failures | The check keys on the specific probe lines, exit status and `Gtk:ERROR`, not on any stderr output. |

---

## Implementation Units

### U1. Headless graphics check in Linux CI

**Goal:** a repeatable check that runs Player in the three graphics modes and fails on an abort or a missing probe line.

**Requirements:** R8, R9, KTD4.

**Dependencies:** none. Built first so it can be seen failing on the current code.

**Files:**
- `scripts/test-linux-graphics.sh` (new)
- `.github/workflows/ci.yml` (Linux job: install `xvfb`, `xauth`, `libgl1-mesa-dri`, `libegl-mesa0`; run the script after `scripts/test-linux.sh`)

**Approach:**
1. Generate a 3-second H.264 MP4 (test pattern plus tone) and a 3-second MP3 into a temporary directory with `ffmpeg`, which the CI image already installs.
2. For each mode in KTD4, start the debug `Player` binary with the file under `xvfb-run -a`, with temporary `XDG_DATA_HOME`, `XDG_CACHE_HOME` and `XDG_CONFIG_HOME`, and capture stderr.
3. Wait up to a fixed timeout for the mode's expected line, then send `SIGTERM` and require exit status 0.
4. Expectations: desktop mode needs `Player: rendered video`; ES mode needs `Player: renderer ready (gles)` and `Player: rendered video` for the MP4, and `Player: renderer ready (gles)` for the MP3; no-GL mode needs `Player: video error` for both files, and no `renderer ready` line.
5. A `Gtk:ERROR` line or an exit by signal fails the run, per KTD4; other warnings and `CRITICAL` lines do not. Print the captured stderr on failure.

**Execution note:** run the script against the unchanged code first and record which modes fail. The probe lines from KTD5 do not exist yet, so the first run fails anyway; what matters is that ES-only or no-GL aborts the process (R9).

**Patterns to follow:** `scripts/test-linux.sh` (bash, `set -euo pipefail`, `cd` to repo root); the `PLAYER_RENDER_PROBE` handling in `Sources/PlayerGTK/VideoArea.swift`.

**Test scenarios:**
- Covers AE5. Desktop mode with the MP4: rendered-video line appears and the app exits 0 on `SIGTERM`.
- Covers AE1. ES-only mode with the MP4: `renderer ready (gles)` and rendered-video lines appear; exit 0.
- Covers AE2. ES-only mode with the MP3: `renderer ready (gles)` appears; exit 0.
- Covers AE3. No-GL mode with the MP4 and with the MP3: `video error` appears, no `renderer ready` line, the process is still running when `SIGTERM` arrives, exit 0.
- Against the unchanged code: at least one of the ES-only or no-GL runs ends in an abort.

**Verification:** the script fails on the current code in at least one of the two target modes and passes after U2 and U3. The Linux CI job runs it.

### U2. Accept desktop OpenGL or OpenGL ES in the video area

**Goal:** the video area gets a context on ES-only drivers and reports its errors outside realize.

**Requirements:** R1, R2, R3, R5; KTD1, KTD2, KTD5.

**Dependencies:** U1 (to see the change take effect).

**Files:**
- `Sources/PlayerGTK/VideoArea.swift`

**Approach:**
1. In `init`, allow both APIs and remove the required-version call (KTD1).
2. In `realize`, schedule each `onError` call with `GLibScheduler.shared.perform` instead of calling it inline (KTD2). Guard the scheduled call with a weak or unowned reference consistent with the existing update callback.
3. After the renderer is created, print the KTD5 renderer line when the probe is on, reading the API from the area's context.

**Patterns to follow:** the existing `GLibScheduler.shared.perform` use in the mpv update callback in the same file; the existing probe print for rendered video.

**Test scenarios:** covered by U1's ES-only scenarios (AE1, AE2) and desktop scenario (AE5). No unit test: realizing a `GtkGLArea` needs a display, which `PlayerGTKTests` does not have; U1 is the seam that catches this, and it misses Wayland, covered by the manual check.

**Verification:** U1's desktop and ES-only modes pass.

### U3. Show graphics errors on a stack page without destroying the player

**Goal:** a graphics error shows the existing error page after the map pass, keeps the player widgets alive, and resets when the user leaves the player page.

**Requirements:** R4, R5, R6, R7; KTD3, KTD5. The no-playback rule follows the Key Decision that governs R4.

**Dependencies:** U2 (deferred `onError`).

**Files:**
- `Sources/PlayerGTK/MainWindow.swift`

**Approach:**
1. In `buildPlayerPage`, wrap the `EpisodeSidebar` widget and a status page in a `GtkStack`, and set the stack as the toolbar content. Build the status page once with today's icon, title and "Back to History" button.
2. `showVideoError` sets the message and makes the status page the visible child instead of replacing the toolbar content. Print the KTD5 error line when the probe is on.
3. When the player page is popped (`showPlayer(false)`), make the player child visible again.
4. Keep fullscreen handling (`fullscreenChanged`) working: it moves the controls between `videoBox` and the revealer, both still inside the player child.

**Patterns to follow:** existing `UI` helpers and `adw_status_page_*` calls in `showVideoError`; the page lifetime note on `g_object_ref_sink` in `buildPlayerPage`.

**Test scenarios:** covered by U1's no-GL scenarios (AE3) and the manual AE4 check. Same seam limit as U2.

**Verification:** U1's no-GL mode passes; the manual check in the Verification Contract passes.

---

## Verification Contract

| Check | Command or action | Proves |
|---|---|---|
| Linux tests in the CI container | `swift:6.2-noble` with the CI apt packages plus U1's, fresh `.build`, `scripts/build-linux.sh debug`, `scripts/test-linux.sh`, then `scripts/test-linux-graphics.sh` | R8, R9, AE1, AE2, AE3, AE5 on GTK 4.14 |
| Regression proof | `scripts/test-linux-graphics.sh` against the unchanged code, before U2 and U3 | R9 |
| CI | Linux job green on the PR, macOS jobs green | R8; macOS unchanged |
| Manual (owner, GNOME Wayland) | Play an MP4 and an MP3 normally; then run with `GDK_DEBUG=gl-disable`, open a file, choose "Back to History", open another file | R3 on Wayland, AE4, R7 |

---

## Definition of Done

- R1–R9 are met, and AE1–AE5 hold.
- `scripts/test-linux-graphics.sh` was seen failing on the unchanged code in at least one target mode and passes with the fix, in the `swift:6.2-noble` container and in CI.
- The Linux suite and macOS CI pass.
- The manual check passes on the owner's machine.
- No experimental or abandoned code from approaches that did not pan out remains in the diff.
