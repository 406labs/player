---
title: Linux Intro and Outro Skip - Plan
type: feat
date: 2026-12-11
topic: linux-intro-outro-skip
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Linux Intro and Outro Skip - Plan

## Goal Capsule

- **Objective:** On Linux, a series episode's opening and ending theme can be skipped with one click or key, as on macOS, without any setup. This plan covers only the intro and outro skip area of the Linux follow-up work. Automatic skipping, the Settings window, subtitle tooling, clip export, TVmaze, OpenSubtitles and Picture in Picture are not active scope.
- **Means:** turn on the audio-fingerprint detection the shared player model already has (KTD1), bundle `ffprobe` and `fpcalc` in the AppImage beside ffmpeg (KTD2), and add the GTK skip button, dismissal, commands and timeline marks (KTD4–KTD6).
- **Product authority:** the repository owner, who is also the only user. Behavior follows the macOS app unless a requirement below says otherwise. The Product Contract outranks the Planning Contract, and both outrank unit text.
- **Branch and delivery:** one pull request from a new branch created from `feat/linux-episodes-history` (PR #22), not from `main`, because it needs that branch's Linux tool lookup and bundled ffmpeg. The PR targets `feat/linux-episodes-history` while #22 is open, otherwise the branch #22 merged into.
- **Stop conditions:** stop and ask if a change would alter macOS behavior, if a needed GTK or libadwaita API is missing on Ubuntu 24.04 (GTK 4.14, libadwaita 1.5), or if a fingerprint test fails on Linux for a reason that needs a change to the detection rules.
- **Finishes and ships:** the implementing agent builds, tests and opens the PR. The owner runs the manual GNOME checks in the Verification Contract and merges.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: changed: R9 now names `ffprobe` alongside `fpcalc`, because research found detection runs only when ffmpeg, ffprobe and fpcalc are all present; the owner confirmed before planning. Nothing else changed.

### Summary

The Linux player detects episode intros and outros with the same audio-fingerprint matching as macOS, shows a Skip Intro / Skip Outro button and the I shortcut while one plays, lets the user dismiss or restore a detection, and marks detected segments on the timeline. The AppImage bundles `ffprobe` and `fpcalc` for it.

### Problem Frame

Watching a series on Linux means seeking past every opening and ending theme by hand. macOS detects these by comparing audio fingerprints across nearby episodes and offers a skip button. The detection logic is already shared and runs on Linux's player model, but it is switched off there because Linux lacked the helper tools it needs. The episodes and history work bundled ffmpeg and taught the app to find tools on Linux, so only `ffprobe`, `fpcalc` and the Linux surfaces are missing.

### Key Decisions

- **Match the macOS behavior and wording.** Carries the parity decision made for the episodes and history work. Governs R1–R10.
- **Automatic skipping waits for the Settings window.** Linux has no Settings window yet, so the auto-skip toggles, the fingerprint storage limit and "Clear stored fingerprints" stay out; detection uses the macOS defaults (auto-skip off, 100 MB fingerprint budget). Governs R11. (session-settled: user-directed — chosen over checkable menu items and over a minimal Settings window now: keep this area to detection and manual skip.)
- **Detected segments are marked on the timeline.** Included for parity even though the Linux timeline is a scale that supports only point marks, so it needs its own drawing. Governs R7, R8. (session-settled: user-approved — proposed for parity with the extra GTK work surfaced; the owner confirmed.)

### Requirements

**Detection**

- R1. On Linux, intro and outro detection runs for opened videos exactly as on macOS: the same matching rules, nearby episodes and retained fingerprints, background queue, time budget, and cancellation on file or audio-track change.
- R2. Fingerprints, results and dismissals are stored under the Linux data folder (`$XDG_DATA_HOME/Player/Intros`), separately from any macOS data for the same file.
- R3. When `fpcalc`, `ffprobe` or ffmpeg is missing, playback works normally and no skip button or timeline mark appears.

**Skipping and dismissal**

- R4. While playback is inside a detected intro or outro, a "Skip Intro" or "Skip Outro" button appears over the video, in windowed and fullscreen playback, and pressing it or the I key seeks to the segment's end.
- R5. The button's right-click menu offers "Dismiss this intro" / "Dismiss this outro", which removes that detection for the file.
- R6. The main menu has "Skip Intro or Outro" (I), and separate "Dismiss Intro" and "Dismiss Outro" items that read "Restore Intro Detection" / "Restore Outro Detection" while dismissed and run detection again when chosen. The shortcuts window lists I as "Skip intro or outro".

**Timeline**

- R7. The timeline marks each detected intro and outro as a dashed segment, distinct from the played and unplayed fill and from bookmark marks, in windowed and fullscreen playback.
- R8. Marks stay after playback passes the segment, follow the selected track's audio delay, and disappear when the segment is dismissed.

**Packaging and docs**

- R9. The Linux AppImage bundles `ffprobe` and `fpcalc` beside Player with their licenses, and a source build uses the system's tools when installed.
- R10. The Linux sections of `README.md` and `docs/guide.md` describe intro and outro skipping and name `libchromaprint-tools` for source builds.

**Deferred behavior**

- R11. Automatic skipping stays off on Linux, with no control to turn it on, until a Settings window exists.

### Acceptance Examples

- AE1. **Covers R4.** Given an episode whose intro was detected at 1:10–2:40, when playback is at 1:30 the Skip Intro button shows; pressing I seeks to 2:40 and the button goes away.
- AE2. **Covers R5, R6, R8.** Given a detected outro, when the user dismisses it, the button and its timeline mark disappear and the menu item reads "Restore Outro Detection"; choosing that item runs detection again.
- AE3. **Covers R3.** Given a source build with no `fpcalc` installed, an episode plays normally with no button, mark or error.
- AE4. **Covers R11.** Given a detected intro and playback running through it, Linux never seeks past it unless the user presses the button or I.

### Scope Boundaries

- Automatic skipping, the fingerprint storage limit and "Clear stored fingerprints": they arrive with the Settings window.
- "Intro" / "Outro" labels in timeline hover previews: Linux has no timeline previews yet.
- Picture in Picture hover controls: Linux has no Picture in Picture.
- Changes to the detection rules themselves.
- Sharing fingerprint data between macOS and Linux for the same file.
- Not built: an error or notice when a helper tool is missing. macOS shows none either, and R3 asks for silent fallback.

### Dependencies / Assumptions

- Depends on PR #22 (`feat/linux-episodes-history`): the Linux `ExternalTool` lookup and ffmpeg bundled in the AppImage.
- The shared model's intro/outro logic runs unchanged on Linux once its capability flag is on.
- Ubuntu 24.04's `libchromaprint-tools` package provides `/usr/bin/fpcalc` and `/usr/share/doc/libchromaprint-tools/copyright`; ffprobe comes from the `ffmpeg` package already installed for packaging.

### Sources / Research

- `docs/guide.md` (macOS, "Episode intros and outros"): the behavior this plan matches.
- `Sources/Player/EpisodeSkipButton.swift`, `Sources/Player/ContentView.swift` (button placement), `Sources/Player/PlayerSlider.swift` (dashed segments), `Sources/Player/PlayerApp.swift` (menu items, I key, enabled and title rules), `Sources/Player/ShortcutSheet.swift`.
- `Sources/PlayerCore/IntroAnalysis.swift`: the ffmpeg, ffprobe and fpcalc requirement and the silent fallback when one is missing.
- `Sources/PlayerPresentation/PlayerModel.swift`: `canSkipSegment`, `skippableSegment`, `playbackIntro` / `playbackOutro` (audio-delay adjusted), `skipSegment`, `dismissSegment`, `detectIntro(reset:)`, the two `capabilities.introDetection` gates, and `smokeTestSegments`.
- `Sources/PlayerGTK/LinuxEnvironment.swift`, `Sources/PlayerGTK/TimelineBookmarks.swift` (`TimelineTrack` geometry), `Sources/PlayerGTK/MainWindow.swift` (overlay, fullscreen re-parenting, menu rebuild and action-enable bindings).
- `docs/plans/2026-12-11-1107-feat-linux-episodes-history-plan.md`: the parity decision, the ffmpeg bundling and the Linux tool lookup this work builds on.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **Linux turns on `introDetection` only.** `LinuxEnvironment.capabilities` becomes `.none` with `introDetection` set; transcript extraction, episode ordering, file-manager progress and subtitle styling stay off. The flag gates only detection on audio activation and auto-skip, and auto-skip stays inert because both preferences default to false and nothing on Linux sets them (R11). Instantiates R1, R11.
- KTD2. **The AppImage bundles `ffprobe` and `fpcalc` the way it bundles ffmpeg.** Each is passed to linuxdeploy as another `--executable`, so it lands beside `Player` where `ExternalTool` looks first. `fpcalc` comes from Ubuntu's `libchromaprint-tools`; its copyright file is copied into the AppDir, and ffprobe shares ffmpeg's. The packaging script smoke-runs each bundled tool, and the release job's "without system packages" step also removes `libchromaprint-tools` and `libchromaprint1` before running the extracted tools. Instantiates R9. (session-settled: user-approved — follows the ffmpeg bundling decision for the episodes and history work.)
- KTD3. **Linux CI installs `libchromaprint-tools`.** This turns on the fingerprint tests that are skipped on Linux today, so detection is actually proven on Linux. A test that fails for a platform reason is fixed in this work; one that would need a change to the detection rules triggers the stop condition. Instantiates R1.
- KTD4. **The skip button is an overlay on the video, not on the whole player box.** The video widget gets its own overlay, and the button sits at its bottom-end with the macOS 24 px insets, so it never covers the windowed controls. In fullscreen, where the controls float over the video, its bottom margin grows by the controls' height while they are revealed. Visibility follows `model.skippableSegment`, recomputed on `playbackProgress.changed` as well as on observed model state, because `position` is not observable. A right-click opens a one-item popover. Instantiates R4, R5.
- KTD5. **Skip and dismiss are catalog commands; dismiss titles are built per state.** `skip-segment` (I, playback group, available when `skippableSegment != nil`) and `dismiss-intro` / `dismiss-outro` (no key; available when loaded and the segment is detected or dismissed; perform dismisses a detected segment, and on an already dismissed one clears the dismissal by running `detect…(reset: true)`, which is the Restore item). The menu builds the two dismiss items with state-dependent titles, the way bookmark items are built, and rebuilds when `introDismissed`, `outroDismissed`, `playbackIntro` or `playbackOutro` change. `skip-segment`'s enabled state is also refreshed on `playbackProgress.changed`. Instantiates R6.
- KTD6. **Timeline segments are a drawing area laid over the scale.** The timeline scale is wrapped in an overlay with a non-targetable `GtkDrawingArea` that strokes a dashed line over each detected segment's span of the trough, drawn with cairo through `gtk_drawing_area_set_draw_func` (GTK 4.0). Segment x-ranges come from the existing `TimelineTrack` geometry, merged when they overlap, with the macOS dash and gap lengths. GTK cannot cut gaps out of the scale's own trough, so the dashes are drawn on top in the widget's foreground color, which keeps them distinct from the played and unplayed fill in both themes and in the fullscreen OSD style. The stroke skips the slider knob's current span (`gtk_range_get_slider_range`), so the knob stays on top as on macOS; the area therefore redraws on `playbackProgress.changed` while the knob is inside or next to a segment. The drawing moves with the controls in fullscreen. Instantiates R7, R8.
- KTD7. **Only GTK 4.14 / libadwaita 1.5 APIs.** The development machine has newer headers, so newer calls compile locally and fail CI.

### High-Level Technical Design

```mermaid
flowchart LR
  A[audio activated] -->|introDetection on| D[IntroAnalysis: ffmpeg, ffprobe, fpcalc]
  D -->|tools missing| N[no segment, no UI]
  D --> S[playbackIntro / playbackOutro, audio-delay adjusted]
  S --> B[skip button over video]
  S --> T[dashed marks over timeline]
  S --> M[menu: Skip / Dismiss / Restore, key I]
  B -->|click or I| K[skipSegment: seek to end + indicator]
  B -->|right-click Dismiss| X[dismissSegment]
  M -->|Restore| R[detect reset:true]
```

### Assumptions

- The macOS dash length (up to 5 px) and gap (up to 3 px) read well at the GTK trough height; the exact stroke width is tuned at implementation and checked by the owner.

### Deferred to Implementation

- The exact way the button learns the fullscreen controls' height.
- How the drawing area limits progress-driven redraws to when the knob is near a segment.
- Which Linux-specific fixes, if any, the newly enabled fingerprint tests need.

### Risks

- **Fingerprint tests never ran on Linux.** Enabling them may surface platform differences (ffmpeg version, decoder output). Mitigation: KTD3's fix-or-stop rule.
- **AppImage size.** `fpcalc` and `ffprobe` share the libav libraries already bundled, so growth should be small; the PR reports it.

---

## Implementation Units

### U1. Turn on detection on Linux and prove it in CI

- **Goal:** Linux runs the shared intro/outro detection, and Linux CI runs the fingerprint tests.
- **Requirements:** R1, R2, R3, R11; KTD1, KTD3.
- **Dependencies:** none.
- **Files:**
  - Modify `Sources/PlayerGTK/LinuxEnvironment.swift`.
  - Modify `Tests/PlayerGTKTests/LinuxEnvironmentTests.swift`.
  - Modify `.github/workflows/ci.yml` (add `libchromaprint-tools` to the Linux job).
  - Modify Linux-specific code or tests in `Sources/PlayerCore/Intro*.swift` / `Tests/PlayerCoreTests/Intro*Tests.swift` only if a fingerprint test fails for a platform reason.
- **Approach:** set `introDetection` in the Linux capabilities and update the capabilities test to expect exactly that flag on. Install `libchromaprint-tools` locally and run the fingerprint tests before touching CI.
- **Patterns to follow:** `LinuxEnvironmentTests.featuresWithoutLinuxViewsAreOff`; the `.enabled(if:)` gating in `IntroAnalysisTests`.
- **Test scenarios:**
  - Linux capabilities have intro detection on and the four other flags off.
  - Covers AE4. With a segment forced through `smokeTestSegments` and playback running through it with default preferences, the position is never moved past the segment without a skip command.
  - With intro detection on and no forced segments, a loaded video whose detection produces no result leaves `playbackIntro` and `playbackOutro` nil and sets no notice.
  - The existing fingerprint tests pass on Linux with `fpcalc` and ffmpeg installed.
- **Verification:** the full Linux suite passes locally with `libchromaprint-tools` installed and in CI.

### U2. Bundle ffprobe and fpcalc in the AppImage

- **Goal:** release AppImages carry working `ffprobe` and `fpcalc` with their licenses.
- **Requirements:** R9; KTD2.
- **Dependencies:** none.
- **Files:**
  - Modify `scripts/package-appimage.sh`.
  - Modify `.github/workflows/release.yml` (install `libchromaprint-tools`; remove it, `libchromaprint1` and `ffmpeg` in the check step; run each extracted tool).
- **Approach:** add `--executable` entries for the system `ffprobe` and `fpcalc`, copy `/usr/share/doc/libchromaprint-tools/copyright` into the AppDir, and after packaging run `ffprobe -version` and `fpcalc -version` from the AppDir with `LD_LIBRARY_PATH` unset, without piping through `head`.
- **Execution note:** packaging; prove it with the packaging smoke check, not unit tests.
- **Patterns to follow:** the ffmpeg lines added to `scripts/package-appimage.sh` and the release check step in the episodes and history work.
- **Test expectation:** none -- packaging; verified by the smoke check and an extracted run.
- **Verification:** `scripts/package-appimage.sh` succeeds locally; the extracted AppImage's `ffprobe` and `fpcalc` resolve all libraries from the AppDir; the PR states the size growth.

### U3. Skip button over the video

- **Goal:** the macOS Skip Intro / Skip Outro button with its dismiss menu, in windowed and fullscreen playback.
- **Requirements:** R4, R5; KTD4, KTD7.
- **Dependencies:** U1.
- **Files:**
  - Create `Sources/PlayerGTK/SegmentSkipButton.swift`.
  - Modify `Sources/PlayerGTK/MainWindow.swift` (video overlay, fullscreen margin).
  - Modify `Sources/PlayerGTK/HistoryLabels.swift` or a new pure helper for the button's label, tooltip and visibility state.
  - Test `Tests/PlayerGTKTests/SegmentSkipButtonTests.swift`.
- **Approach:**
  1. Label "Skip Intro" / "Skip Outro" with a skip-forward icon, tooltip "Skip Intro (I)", `osd` styling; clicking calls `model.skipSegment`.
  2. Show it when `model.skippableSegment` is non-nil; recompute on `playbackProgress.changed` and on `playbackIntro`, `playbackOutro`, `loaded`, `isSeeking`.
  3. Right-click opens a popover with "Dismiss this intro" / "Dismiss this outro" calling `model.dismissSegment`.
  4. Place it at the video's bottom-end; in fullscreen add the controls' height while they are revealed.
- **Patterns to follow:** `Sources/PlayerGTK/IndicatorOverlay.swift` (overlay child, OSD styling), `ControlsBar.swift` progress subscription, `TimelineBookmarks.swift` (capture-phase right-click and `UI.contextPopover`).
- **Test scenarios:**
  - Covers AE1. With a forced intro 70–160 s and playback at 90 s, the skippable segment is the intro and the label reads "Skip Intro"; skipping moves the position to 160 s and the segment is no longer skippable.
  - At 159.95 s (less than 0.1 s from the end) nothing is skippable.
  - With both a forced intro and outro, only the one containing the position is offered.
  - Covers AE2. Dismissing the outro clears `playbackOutro` and `outroDismissed` becomes true.
- **Verification:** on GNOME, the button appears and disappears with the segment, sits above the controls in windowed mode and above the floating controls in fullscreen, and its right-click dismisses.

### U4. Skip and dismiss commands, menu and shortcuts

- **Goal:** I skips, the menu carries Skip Intro or Outro and stateful Dismiss/Restore items, and the shortcuts window lists I.
- **Requirements:** R6; KTD5.
- **Dependencies:** U1.
- **Files:**
  - Modify `Sources/PlayerGTK/PlayerCommands.swift`, `Sources/PlayerGTK/PlayerMenus.swift`, `Sources/PlayerGTK/MainWindow.swift` (menu rebuild binding, progress-driven enabled state).
  - Modify `Tests/PlayerGTKTests/PlayerCommandsTests.swift`, `Tests/PlayerGTKTests/PlayerMenusTests.swift`.
- **Approach:** add the three commands to the playback group after "Jump to time"; build the two dismiss menu items with state titles; remove "intro", "outro" and "i" from the forbidden lists while keeping the other deferred features forbidden; update the shortcut table, rows and menu section expectations; let the title-equals-catalog test accept the stateful dismiss titles.
- **Patterns to follow:** the bookmark menu items and the `episodes` command added in the episodes and history work.
- **Test scenarios:**
  - I maps to exactly `skip-segment`, and no key is bound twice.
  - With nothing skippable, `skip-segment` is unavailable and activating it changes nothing.
  - Inside a forced intro, activating `skip-segment` seeks to its end.
  - The menu reads "Dismiss Intro" with a detected intro and "Restore Intro Detection" after dismissal; activating the restore item clears the dismissal and runs detection again.
  - Dismiss items are unavailable with nothing loaded.
  - The shortcuts window lists "Skip intro or outro: I" in the playback group.
- **Verification:** all PlayerGTK tests pass with the updated invariants.

### U5. Dashed segment marks on the timeline

- **Goal:** detected intros and outros are marked on the timeline as on macOS.
- **Requirements:** R7, R8; KTD6, KTD7.
- **Dependencies:** U1.
- **Files:**
  - Create `Sources/PlayerGTK/TimelineSegments.swift` (drawing area plus pure geometry).
  - Modify `Sources/PlayerGTK/ControlsBar.swift` (wrap the scale in an overlay).
  - Modify `Sources/PlayerGTK/GTK/Signals.swift` (a draw-function helper).
  - Test `Tests/PlayerGTKTests/TimelineSegmentsTests.swift`.
- **Approach:** a pure function turns the segments, the duration, the `TimelineTrack` and the knob's span into merged x-ranges and dash runs that leave the knob uncovered; the drawing area strokes them with cairo and redraws when segments, duration or its allocation change, and on progress while the knob is near a segment.
- **Patterns to follow:** `TimelineTrack` in `TimelineBookmarks.swift` and its tests; macOS `PlayerSlider.swift` dash and gap lengths.
- **Test scenarios:**
  - An intro 60–150 s on a 1,500 s file over a 300 px track starts at x = 12 and ends at x = 30, offset by the track start.
  - Overlapping intro and outro ranges merge into one run.
  - Covers AE2. A dismissed segment produces no range.
  - With an unknown duration there are no ranges.
  - A segment shorter than one dash still produces at least one dash.
  - With the knob inside a segment, the dash runs leave the knob's span uncovered.
- **Verification:** on GNOME, the dashes show over the segment in light and dark themes and in fullscreen, stay after passing the segment, and vanish on dismissal.

### U6. Docs

- **Goal:** the Linux docs describe intro and outro skipping.
- **Requirements:** R10.
- **Dependencies:** U1–U5.
- **Files:** `README.md`, `docs/guide.md`, `docs/development.md` if it lists bundled tools.
- **Approach:** add a Linux "Intros and outros" subsection (button, I, dismiss/restore, marks, local fingerprints under `~/.local/share/Player/Intros`, automatic skipping not yet available), add I to the Linux keyboard list, drop "Skip intro/outro" from the macOS-only list, and add `libchromaprint-tools` to the source-build note.
- **Test expectation:** none -- documentation.
- **Verification:** the docs match the shipped behavior.

---

## Verification Contract

| Check | Command or action | Proves |
|---|---|---|
| Linux build | `scripts/build-linux.sh` | Builds against the system GTK/libadwaita |
| Linux tests | `scripts/test-linux.sh` with `libchromaprint-tools` installed | U1, U3–U5 tests and the fingerprint tests on Linux |
| Baseline | CI `build_linux` job (`swift:6.2-noble`) | No API above GTK 4.14 / libadwaita 1.5 (KTD7) |
| macOS | CI macOS jobs | macOS unchanged |
| AppImage | `scripts/package-appimage.sh` | ffprobe and fpcalc bundled and runnable (U2) |
| Manual GNOME | Play two episodes of a series sharing an opening | R4–R8, AE1 and AE2 in windowed and fullscreen playback, light and dark themes |
| Manual, no fpcalc | A source build run with `libchromaprint-tools` uninstalled plays an episode | AE3: no button, mark or error |

---

## Definition of Done

- Every requirement R1–R11 is met, and AE1–AE4 hold.
- Linux and macOS CI pass, including the fingerprint tests on Linux.
- The AppImage packages ffprobe and fpcalc and its smoke check passes; the PR states the size growth.
- The manual GNOME checks pass on the owner's machine.
- No experimental or abandoned code from approaches that did not pan out remains in the diff.
