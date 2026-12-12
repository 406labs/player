---
title: Linux Clip Export - Plan
type: feat
date: 2026-12-12
topic: linux-clip-export
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Linux Clip Export - Plan

## Goal Capsule

- **Objective:** Linux users can trim, preview and save a section of the open video or audio from inside the player, the same way macOS users do.
- **Product authority:** the repository owner. Behavior and wording follow the macOS clip export (`docs/guide.md`, "Clip export"; `Sources/Player/ClipExportView.swift`, `Sources/Player/ClipRangeTimeline.swift`), with the Linux differences in Key Decisions.
- **Means:** a GTK trim panel and status bar over the shared clip state (KTD4–KTD7), a timeline-only frame source (KTD2), and cancellation through the shared helper-process stop (KTD1).
- **Execution profile:** one pull request, branched from `feat/linux-subtitle-timing` and opened against it (stacked on PR #36), because it needs `ChildProcess.stop` and the drawer area below the video. Retarget to `main` once #36 merges. macOS behavior must stay the same; the only shared-code changes are the cancel path, the frame-source option, the Linux ffmpeg message and an ffmpeg resolver seam on the export job and controller (KTD3).
- **Stop conditions:** stop and ask if parity needs a change to shared `PlayerModel` or `ClipExportController` behavior, if a shared change alters what macOS shows, or if a needed GTK API is missing on GTK 4.14.
- **Container checks:** `player-ci:noble` with the `player-build` volume; no apt or installs inside the containers.
- **Finishes and ships:** the implementing agent builds and tests in that image, checks the panel under Xvfb, opens the stacked pull request, and watches CI including the macOS jobs (macOS is verified only by CI). The owner checks the panel's look and drag feel in GNOME.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: restructured, no scope change: R2 and R7 now name the edge each key moves, matching the macOS behavior they already adopted; the "Show in Files" decision governs R14 instead of R13; Escape applies to any text field in the panel.

### Summary

The Linux player gains the macOS clip export panel below the video. It opens with **Ctrl+Alt+E** or **File → Export Clip…**, and supports trimming on a timeline of frames, previewing the selection, choosing a name, output mode and subtitle track, and exporting with progress and cancel. Mark Clip Start/End and Export Clip Between Bookmarks come with it.

### Problem Frame

Linux users cannot save part of a video from the player today; they have to leave for ffmpeg or a separate editor. On macOS this is one panel. The export itself (`ClipExport`), the selection rules (`ClipSelection`) and the panel's state (`ClipExportController` and the clip actions on `PlayerModel`) are already shared code, so what Linux lacks is the panel, its timeline, the menu entries and a frame source for the timeline thumbnails. Cancelling an export on Linux also hangs for up to 30 s today, because `ClipExport` stops ffmpeg with `terminate()`, which never reaches a child started from a dispatch queue (`docs/solutions/runtime-errors/linux-process-terminate-never-reaches-children-started-from-dispatch-queues.md`).

### Key Decisions

- **Full parity with macOS.** Every trimming, preview, output and progress behavior of the macOS panel comes over. Governs R1–R14. (session-settled: user-directed — chosen over a basic version without the frame timeline, or an MP4-only minimum)
- **Panel below the video, independent of the other panels.** As on macOS, it can be open together with the visual subtitle sync drawer (stacked below the video), the subtitle timing panel or the episode sidebar. Governs R1.
- **"Show in Files" instead of "Show in Finder".** It opens the export folder with the first file selected, since GTK selects one file at a time. Governs R14.
- **Timeline thumbnails come from ffmpeg,** as the history cards' frames do on Linux; on a slow machine they fill in progressively. Governs R4.
- **Cancelling stops ffmpeg at once on both platforms.** Clip export uses the shared helper-process stop; macOS behavior does not change. Governs R12.
- **Escape closes the panel, as on macOS.** With the panel open and no text field in it being edited, Escape closes it; a second Escape leaves fullscreen. A drag in progress on the visual subtitle timeline still takes the first Escape. Governs R1. (session-settled: user-approved — chosen over leaving Escape to fullscreen only: macOS parity)
- **An export keeps running when another file opens,** as the shared model already does on macOS; the status bar stays and **Details** reopens a read-only panel for that export. Governs R14. (session-settled: user-approved — chosen over cancelling on file change: macOS parity)

### Requirements

**Opening**

- R1. **Ctrl+Alt+E** and **File → Export Clip…** toggle a trim panel below the video, in a window and in fullscreen; opening pauses playback, and Escape closes it unless a text field in the panel is being edited. Fullscreen controls stay visible while the panel is open.
- R2. **Playback → Mark Clip Start** (**Alt+[**) and **Mark Clip End** (**Alt+]**) set the range before the panel opens; while it is open they move the start and the end to the playhead. **Export Clip Between Bookmarks…** opens the panel with the range between the bookmarks around the current position, and is available only when such a pair exists.
- R3. Closing the panel keeps the chosen range for the current file; opening another file clears it.

**Trimming**

- R4. A timeline shows frames across the visible range, with start and end handles and the selected range highlighted. Dragging a handle trims, dragging the top of the selection moves it, and dragging the frames scrubs the video.
- R5. Scrolling pans and Ctrl+scroll zooms the timeline; **Fit selection** and **Full video** reset the view.
- R6. Start and end each have a time field, **−** and **+** to move one frame, and a button to set it to the playhead. Invalid times are rejected with the macOS message.
- R7. With the timeline focused, Left/Right move the last-dragged handle (the start by default) one frame, or one second with Shift.
- R8. **Play selection** plays the selected range and stops at its end; it toggles to **Stop preview**.

**Output**

- R9. The panel offers a clip name, the output modes the file supports (video and audio in one file, video only, audio only, video and audio as separate files) and the audio track that will be used.
- R10. A subtitle picker defaults to the current supported track. Subtitles are always a separate SRT that applies the track's saved timing corrections, keeps only lines inside the clip, and shifts them to the clip's start; tracks that cannot become SRT are marked unavailable.
- R11. **Choose folder & export…** picks a folder; each export goes into a new folder there and never replaces an existing one.

**Progress and results**

- R12. During an export the panel shows progress and **Cancel export**. Cancelling stops at once and leaves no partial output.
- R13. When the export finishes the panel reports the number of files and offers **Show exported files**. Errors appear in the panel, including a Linux-worded message when ffmpeg is missing.
- R14. Closing the panel during an export leaves a small status bar with progress, **Details** (reopens the panel) and **Cancel**; after it finishes, the bar offers **Show in Files** and dismiss.

**Shortcuts and help**

- R15. The new commands appear in the menus, the shortcuts dialog and `docs/guide.md`, and the guide no longer lists clip export as macOS-only.

### Acceptance Examples

- AE1. **Covers R1, R4, R11, R13.** With a video open, **Ctrl+Alt+E** opens the panel; dragging the end handle to 0:10 and exporting to a folder produces one MP4 of about 10 s in a new folder, and **Show exported files** opens that folder.
- AE2. **Covers R12.** Cancelling a long export returns within about a second and leaves no partial folder.
- AE3. **Covers R2.** With bookmarks at 1:00 and 2:00 and the playhead at 1:30, **Export Clip Between Bookmarks…** opens the panel with 1:00–2:00 selected.
- AE4. **Covers R10.** Exporting 1:00–1:10 with an SRT whose timing was shifted +2 s produces an SRT whose first line starts at the shifted time minus 1:00.

### Scope Boundaries

- Picture in Picture and the online integrations stay macOS-only.
- No new output formats, codecs or quality settings beyond what macOS offers.
- Moving the duplicated macOS-only trim timeline into shared code is not part of this work.
- Considered and not built: feedback when the desktop has no file manager for **Show exported files** (GTK's launcher fails silently). The AppImage targets GNOME and KDE desktops, which have one; a user report would change this.
- Considered and not built: committing a time field on focus loss. macOS commits on Enter only; parity keeps that.

### Deferred to Follow-Up Work

- Moving the shared rules of the two macOS-only timelines (clip trim and visual subtitle sync) into `PlayerCore`, so macOS and Linux stop duplicating them.

### Dependencies / Assumptions

- PR #36 (subtitle timing) lands first or this work ships stacked on it; it provides the shared helper-process stop and the drawer area below the video.
- The Linux AppImage bundles ffmpeg; source builds need ffmpeg on `PATH`.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **`ClipExportJob.cancel` stops ffmpeg with `ChildProcess.stop`.** The job runs on a dispatch queue, so on Linux `terminate()` never reaches the child (`docs/solutions/runtime-errors/linux-process-terminate-never-reaches-children-started-from-dispatch-queues.md`); quit-time cancel (`PlayerModel.shutdown`) depends on the same fix. macOS keeps `terminate()` inside `ChildProcess.stop`. Governs R12.
- KTD2. **A timeline-only instance of the frame extractor with millisecond times.** `HistoryStill` floors requests to whole seconds and shares one queue and a 32-frame cache with the history cards, so zoomed clip timelines would repeat frames and churn the cards' cache. Give `HistoryStill` a precision option (whole seconds for cards, milliseconds for the timeline) and a second shared instance with its own queue and cache for the clip timeline. Cancellation stays task-based, as `HistoryFrames` already uses it. Governs R4.
- KTD3. **The ffmpeg-missing message names the platform's install path.** `ClipExportJob` and `ClipExportController` take an injectable ffmpeg resolver (the `HistoryStill`/`SubtitleWaveformLoader` pattern), defaulting to today's `ExternalTool.path("ffmpeg")` lookup, so tests can force the missing path and run an export through a fake; `PlayerModel` keeps the default. Linux says to install FFmpeg with the package manager, macOS keeps its Homebrew text. Governs R13.
- KTD4. **Pure `ClipTimelineState` for the timeline's geometry and input rules,** mirroring `VisualTimelineState`: x/time mapping over the controller's viewport, handle/move/scrub hit-testing with the macOS slops, drag updates through `ClipSelection.set`/`move`, keyboard deltas (one frame, one second with Shift, last-dragged edge, start by default), scroll-to-pan/zoom conversion, and the eight tile-centre times. A drag records the media session so a file change ends it. Governs R4, R5, R7.
- KTD5. **Thumbnails are eight `GtkPicture` tiles under a transparent drawing area.** No GTK code paints a `GdkTexture` into Cairo today; stacking pictures in a homogeneous box beneath the Cairo layer (dim, selection border, handles, labels, playhead) avoids a texture-to-surface path. Frames load one after another after a 0.18 s debounce and are dropped by generation when the viewport or file changes, as on macOS and in `HistoryFrames`. No frames are requested for a source without video. Governs R4.
- KTD6. **The panel binds `showClipExport` to a `GtkRevealer`, like the visual subtitle drawer,** and ignores the AppKit-only `clipPanelVisibility`. The panel and the status bar go in the window's video column below the visual drawer; the controls stay last, which is where fullscreen re-parenting puts them back. In fullscreen the controls float over the video only (PR #36, `10cd065`), so they never cover the panel or the bar, as on macOS where `ClipExportView` and `ClipExportStatusView` sit below the HUD. `hideIdleControls` adds `showClipExport`. Governs R1, R14.
- KTD7. **Left/Right/Shift+arrows yield to the clip timeline while it has focus,** through one rule beside `VisualSyncText.timelineClaims`. **Escape is handled by the window, not yielded:** in the capture-phase shortcut handler, while the panel is open, no text field has focus and no visual-timeline drag is running, Escape sets `showClipExport = false` and is consumed, as macOS's window-wide key monitor does (`PlayerApp.installKeys`). Otherwise Escape falls through to exit-fullscreen as today. A rule that only declines Escape would leave nothing to close the panel, because GTK then delivers the key to the focused widget, which is usually outside the panel. Governs R1, R7.
- KTD8. **Time fields are two-way with a focus guard.** Model-driven text (drags, −/+, marks) does not overwrite the field the user is typing in; edits stop the preview; Enter commits through `adjustClipEdge` and fits the view, as on macOS. Governs R6.
- KTD9. **A new "Clip export" shortcut group,** placed between Audio & subtitles and Window & app like the macOS shortcut sheet. "Export Clip Between Bookmarks…" refreshes its enablement on playback progress, as skip-segment does, because it depends on the unobserved playhead. Governs R2, R15.

### High-Level Technical Design

Which layer owns what: the GTK views only read and call the shared model and controller, which already hold all clip state.

```mermaid
flowchart TB
  Cmd[PlayerCommands: export-clip, mark-clip-start/end, clip-between-bookmarks] --> Model[PlayerModel clip actions]
  Panel[ClipTrimPanel GTK] --> Model
  Panel --> Ctl[ClipExportController]
  Panel --> State[ClipTimelineState pure]
  Panel --> Frames[HistoryStill timeline instance, task-cancelled]
  Bar[ClipExportStatusBar GTK] --> Ctl
  Model --> Ctl
  Ctl --> Job[ClipExportJob ffmpeg]
  Job --> Stop[ChildProcess.stop]
```

Escape routing when several things want it, in order:

```mermaid
flowchart TB
  E[Escape pressed] --> D{Visual subtitle drag in progress?}
  D -->|yes| C1[Cancel that drag]
  D -->|no| P{Clip panel open, no text field focused?}
  P -->|yes| C2[Close the clip panel]
  P -->|no| F{Fullscreen?}
  F -->|yes| C3[Leave fullscreen]
  F -->|no| N[Nothing]
```

### Assumptions

- The shared model's clip behavior (selection, preview, marks, bookmarks range, close-keeps-range, reset on file change) is correct and covered by the existing PlayerCore and PlayerPresentation tests; this work only adds Linux views over it.
- `LinuxFilePicker.pickFolder` and `LinuxFileRevealer.reveal` work as written; neither has been exercised by a Linux feature before.

### Risks

- The GTK panel adds roughly 100 px under the video; with the visual drawer also open, a small window leaves little video. macOS stacks them the same way; the owner judges this in GNOME.
- `GtkGestureDrag` and `GtkGestureClick` order on one widget was not verified for the visual drawer either; the clip timeline has no double-click, so only drags matter here.

---

## Implementation Units

### U1. Cancel clip exports promptly and word the missing-ffmpeg message per platform

- **Goal:** Cancelling or quitting during an export stops ffmpeg at once on Linux, and a missing ffmpeg gives a Linux-appropriate message.
- **Requirements:** R12, R13; KTD1, KTD3.
- **Dependencies:** none.
- **Files:** `Sources/PlayerCore/ClipExport.swift`, `Sources/PlayerPresentation/ClipExportController.swift`, `Tests/PlayerCoreTests/ClipExportTests.swift`.
- **Approach:**
  1. Replace the direct `terminate()` in `ClipExportJob.cancel` with `ChildProcess.stop`.
  2. Add an injectable ffmpeg resolver to `ClipExportJob` and `ClipExportController` (passed through to the job), defaulting to `ExternalTool.path("ffmpeg")`.
  3. Choose the missing-ffmpeg text by platform; macOS text unchanged.
- **Patterns to follow:** `SubtitleWaveformLoader` resolver injection and `cancellingStopsTheDecoderQuickly` in `Tests/PlayerCoreTests/SubtitleWaveformLoaderTests.swift` (started-marker file, `ChildProcessTests.ignoringTerm`, generous 10 s limit).
- **Test scenarios:**
  - Covers AE2. A fake ffmpeg that ignores SIGTERM on Linux, writes a started marker and sleeps 30 s: cancelling after the marker appears completes with "Export cancelled." within 10 s and leaves no output folder. The 10 s bound is margin for a loaded CI runner (the stop itself is immediate); with `terminate()` the child would outlive it by 20 s.
  - A resolver returning nil fails the export with the Linux message on Linux and the Homebrew message on macOS.
  - The existing failure and pre-cancel cases still leave no partial output.
- **Verification:** the cancel test fails when `ChildProcess.stop` is swapped back to `terminate()` on Linux and passes with it.

### U2. A millisecond frame source for the clip timeline

- **Goal:** The clip timeline can request distinct frames at sub-second times without disturbing the history cards' frames.
- **Requirements:** R4; KTD2.
- **Dependencies:** none.
- **Files:** `Sources/PlayerCore/HistoryStill.swift`, `Tests/PlayerCoreTests/HistoryStillTests.swift`.
- **Approach:** add a time-precision option and a second shared instance with its own queue and cache for the timeline; the cards' instance keeps whole seconds and its current limits.
- **Patterns to follow:** existing `HistoryStill` cache key, failure cache, 4 s timeout and task cancellation.
- **Test scenarios:**
  - With ffmpeg available, two requests 0.25 s apart on a generated clip with changing frames return different images from the timeline instance and the same image from the cards' instance.
  - A timeline request does not evict a cached card frame (separate cache).
  - Cancelling the requesting task stops the extraction, as for card frames.
- **Verification:** HistoryStill tests pass, including the existing card behavior unchanged.

### U3. Timeline rules for Linux

- **Goal:** All pixel, hit-testing, drag, keyboard and scroll rules of the clip timeline exist as tested pure logic before any GTK code uses them.
- **Requirements:** R4, R5, R7; KTD4.
- **Dependencies:** none.
- **Files:** `Sources/PlayerGTK/ClipTimelineState.swift`, `Tests/PlayerGTKTests/ClipTimelineStateTests.swift`.
- **Approach:** mirror `ClipRangeCanvas` geometry (track inset 12 px, track height 48, 10 px handle slop, ±5 px move strip, ties to start), with selection changes going through `ClipSelection` and view changes through the controller's `pan`/`zoom`.
- **Patterns to follow:** `Sources/PlayerGTK/VisualTimelineState.swift` and its tests (600 px fixed width, exact pixel assertions).
- **Test scenarios:**
  - Pixel and time round-trip across a zoomed viewport.
  - A press within 10 px of the end handle starts an end drag; equidistant from both starts a start drag.
  - A press on the selection's top strip starts a move; elsewhere on the track it scrubs.
  - Dragging the start past the end keeps the selection ordered and at least one frame long (via `ClipSelection.set`).
  - Moving the selection keeps its length and stays inside the file.
  - The preview time is the start for start and move drags, and the end minus one frame for end drags.
  - Left moves the last-dragged edge one frame, Shift+Left one second, and with no prior drag the start edge.
  - Plain scroll pans by the pixel delta's share of the span; Ctrl+scroll zooms around the pointer.
  - The eight frame times are the tile centres of the viewport.
  - A drag begun under one media session is invalid after the session changes.
- **Verification:** the new suite passes in the container.

### U4. The trim panel

- **Goal:** The trim panel below the video does everything R1–R13 describe, with macOS wording.
- **Requirements:** R1, R3–R13; KTD5–KTD8.
- **Dependencies:** U2, U3.
- **Files:** `Sources/PlayerGTK/ClipTrimPanel.swift` (new), `Sources/PlayerGTK/MainWindow.swift`, `Sources/PlayerGTK/GTK/Signals.swift` (only if a missing signal helper is needed), `Tests/PlayerGTKTests/ClipTrimPanelTests.swift` (new).
- **Approach:**
  1. A `ClipExportText` enum holds the macOS strings and formatting (length, status line, mode titles, subtitle "unavailable as SRT" suffix, tooltips, "Ctrl+scroll to zoom") and the macOS accessibility labels ("Clip start", "Move start back one frame", "Set start to the playhead", "Clip range timeline", …), which the icon-only buttons and the timeline set as GTK accessible labels.
  2. Header row: title and length, **Play selection**/**Stop preview**, **Fit selection**, **Full video**, zoom out/in, close (tooltip changes while exporting).
  3. Timeline: overlay of eight picture tiles and a Cairo layer drawing the track, dim, selection border and top bar, handles, five time labels and the playhead; drag, scroll, motion (cursor names for handles and move strip) and key controllers per KTD4; playhead redraw on playback progress. Frames come from the timeline instance (U2) for `exporter.source.media`.
  4. Edge rows: start and end fields (KTD8), −/+ and set-to-playhead buttons.
  5. Options: name field, output dropdown from the source's modes, export button or progress with **Cancel export** or **Show exported files**, subtitle dropdown with unavailable tracks insensitive, audio caption when the mode has audio, format caption.
  6. Status line: error, invalid-range message, "Exported N file(s)", or the hint.
  7. Editable only when not running, without results, and for the current file's source; otherwise read-only (the Details case after a file change).
  8. `MainWindow`: place the panel per KTD6, add `showClipExport` to `hideIdleControls`, add the arrow rule to `acceptsKeys` and the Escape handling to the capture-phase shortcut handler (KTD7).
- **Patterns to follow:** `Sources/PlayerGTK/VisualSubtitleDrawer.swift` (revealer, overlay plus drawing area, accent probe, Pango font created once, `destroyed` guard, gesture wiring), `HistoryFrames` in `Sources/PlayerGTK/HistoryCard.swift` (texture ownership and generation), `SubtitleTimingPanel` dropdown and popover patterns.
- **Test scenarios:** the widget needs a display, so tests cover the wording and the model wiring through `LoadedPlayer`, and the visual checks cover the rest.
  - `ClipExportText` produces the macOS strings for length, status line states and the subtitle suffix.
  - The KTD7 rule: arrows claimed only with timeline focus; Escape closes the panel when it is open, no text field has focus and no visual-timeline drag runs, and otherwise is left to exit-fullscreen.
  - With a loaded video and audio track, opening the panel pauses, and typing an end time then committing moves the selection end and seeks to it.
  - With a folder-picker stub returning a temp folder and a fake ffmpeg, export produces a folder and `Show exported files` reveals it through a recording revealer.
- **Verification:** under Xvfb with `G_DEBUG=fatal-criticals`, the panel opens over a test video (windowed and fullscreen, with the controls not covering it), shows eight distinct thumbnails, dragging the end handle updates the end field and length, preview plays and stops at the end, an export writes a clip, cancel stops it, and no GTK criticals appear.

### U5. The export status bar

- **Goal:** An export started from the panel stays visible and controllable after the panel closes.
- **Requirements:** R14; KTD6.
- **Dependencies:** U4.
- **Files:** `Sources/PlayerGTK/ClipTrimPanel.swift` (or a sibling `ClipExportStatusBar.swift`), `Sources/PlayerGTK/MainWindow.swift`, `Tests/PlayerGTKTests/ClipTrimPanelTests.swift`.
- **Approach:** shown only while the panel is closed and an export is running, finished with files, or failed; progress with percent or "Cancelling export…", **Details** and **Cancel** while running; result text, **Show in Files** and dismiss afterwards; placed below the panel per KTD6.
- **Patterns to follow:** `ClipExportStatusView` in `Sources/Player/ClipExportView.swift`.
- **Test scenarios:**
  - `ClipExportText` status-bar strings for running, cancelling, finished and failed states.
  - Dismiss clears the result through `clearResult`, and Details reopens the panel while running.
- **Verification:** under Xvfb, windowed and fullscreen, closing the panel mid-export shows the bar with progress, cancelling clears it, and a finished export shows **Show in Files**.

### U6. Commands, menus, shortcuts and documentation

- **Goal:** Clip export is reachable and documented on Linux.
- **Requirements:** R1, R2, R15; KTD9.
- **Dependencies:** U4.
- **Files:** `Sources/PlayerGTK/PlayerCommands.swift`, `Sources/PlayerGTK/PlayerMenus.swift`, `Sources/PlayerGTK/ShortcutsDialog.swift`, `Sources/PlayerGTK/MainWindow.swift`, `Tests/PlayerGTKTests/PlayerCommandsTests.swift`, `Tests/PlayerGTKTests/PlayerMenusTests.swift`, `docs/guide.md`, `README.md`.
- **Approach:**
  1. Commands `export-clip` (Ctrl+Alt+E; enabled when the panel is open, a clip can be exported, or an export runs), `mark-clip-start`/`mark-clip-end` (Alt+[ / Alt+]), `clip-between-bookmarks` (no key) with macOS titles and help rows "Mark clip start / end" and "Export clip".
  2. File menu gets Export Clip… and Export Clip Between Bookmarks…; Playback menu gets Mark Clip Start and Mark Clip End.
  3. Refresh `clip-between-bookmarks` enablement on playback progress.
  4. Guide: a Linux clip export section and the macOS-only line without clip export; README lists clip export among the Linux features.
- **Patterns to follow:** the subtitle-timing and visual-subtitle-sync entries added in PR #36; the skip-segment progress refresh in `MainWindow`.
- **Test scenarios:**
  - The command table lists the four commands with their triggers; the "features Linux lacks" test no longer reserves clip words or Alt+[ / Alt+] / Ctrl+Alt+E, and still reserves Ctrl+Alt+P.
  - The shortcuts dialog has a "Clip export" section in the right column between Audio & subtitles and Window & app.
  - Menu sections list the new ids in macOS order.
  - Covers AE3. With bookmarks at 60 s and 120 s and the playhead at 90 s, `clip-between-bookmarks` is enabled and opens the panel with 1:00–2:00; at 130 s it is disabled.
  - Alt+[ with the panel closed sets the clip start and shows the scissors indicator.
- **Verification:** command, menu and shortcut tests pass; the guide no longer calls clip export macOS-only.

---

## Verification Contract

| Check | Command or method | Applies to |
|---|---|---|
| Linux build and full test suite | `./scripts/build-linux.sh debug` then `./scripts/test-linux.sh` inside `player-ci:noble` with the `player-build` volume, no installs | all units |
| Cancel proof | the U1 cancel test fails with `terminate()` swapped back in and passes with `ChildProcess.stop` (Linux) | U1 |
| Visual check | the app under Xvfb with `G_DEBUG=fatal-criticals`, screenshots of the panel, a drag, a running export and the status bar | U4, U5 |
| Graphics regression | `scripts/test-linux-graphics.sh` when present on the base branch | U4 |
| macOS | CI only (`Build and test (macOS)` and the smoke tests); not run locally | U1, U2 |

## Definition of Done

- Every unit's verification holds and the full Linux suite passes in the container.
- The panel, timeline and status bar were checked under Xvfb with no GTK criticals.
- macOS CI is green; macOS clip export behaves as before.
- `docs/guide.md` and `README.md` describe clip export on Linux.
- No experimental or abandoned code remains in the diff.
- The pull request is open against `feat/linux-subtitle-timing`, notes that it retargets to `main` after #36 merges, and lists the owner's manual GNOME checks.

