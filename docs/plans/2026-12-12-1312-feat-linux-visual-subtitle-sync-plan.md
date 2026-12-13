---
title: Linux Visual Subtitle Sync - Plan
type: feat
date: 2026-12-12
topic: linux-visual-subtitle-sync
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Linux Visual Subtitle Sync - Plan

## Goal Capsule

- **Objective:** Linux users can see the audio waveform under the subtitle lines and drag subtitles into place against the sound, as on macOS. This plan covers visual subtitle sync (part B). The subtitle timing panel (part A, `docs/plans/2026-12-12-1240-feat-linux-subtitle-timing-panel-plan.md`) is a prerequisite and ships in the same pull request; it is not active scope here.
- **Product authority:** the repository owner. Behavior and wording follow the macOS visual subtitle sync (`docs/guide.md`, "Visual subtitle sync (POC)"), with the key differences in Key Decisions.
- **Means:** a GTK bottom drawer over the shared timing logic (KTD3–KTD5), with the waveform loader moved from the macOS app into `PlayerCore` (KTD1, KTD2).
- **Execution profile:** one pull request together with part A, on the same branch, after part A's units. The shared loader move touches macOS code, but macOS behavior must stay the same.
- **Stop conditions:** stop and ask if parity needs a change to shared `PlayerModel` behavior, if the loader move changes what macOS shows, or if a needed GTK API is missing on GTK 4.14.
- **Container checks:** `player-ci:noble` with the `player-build` volume; no apt inside the containers.
- **Finishes and ships:** the implementing agent builds and tests in that image, opens the combined pull request with part A, and checks CI, including the macOS jobs. The owner checks the drawer's look and drag feel in GNOME.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: Product Contract unchanged. The three Deferred-to-Planning questions are answered by KTD1 (where the loader lives), KTD3 and KTD4 (drawing, input and placement) and KTD5 (fullscreen controls); they were removed.

### Summary

The Linux player gains the macOS visual subtitle sync drawer below the video, opened with **Ctrl+S** or **Open visual timeline** in the subtitle timing panel. It shows the selected audio track's waveform with subtitle blocks over it. It supports the same navigation, dragging, snapping, keyboard nudges and undo as macOS, with Ctrl for ⌘ and Shift (not Alt) to bypass snapping.

### Problem Frame

With part A, Linux users can align subtitles to a spoken line or fix drift from the panel, but cannot see where speech actually falls. On macOS, visual subtitle sync draws the audio waveform with subtitle blocks over it, so the user can drag a block onto the sound. Its timing rules (`VisualSubtitleTiming`: zoom, snapping), the waveform data type (`AudioWaveform`) and apply/undo (`applyVisualSubtitleSync`, `undoVisualSubtitleSync`) are shared already. The waveform decoder lives in the macOS app (`SubtitleWaveformProvider`), but it only uses Foundation and ffmpeg. The timeline itself is SwiftUI.

### Key Decisions

- **Two plans, one pull request.** This part ships with the panel (part A). (session-settled: user-directed — chosen over one plan with two pull requests, two separate pull requests, or one plan and one pull request)
- **Full parity with macOS.** Every navigation, editing, snapping and undo behavior of the macOS drawer comes over. Governs R1–R14. (session-settled: user-directed — chosen over a core subset without line-and-later drags, onset snapping and cursor scrubbing, or a view-only timeline)
- **Shift bypasses snapping while dragging, not Alt.** Alt-drag moves the whole window in KDE, Xfce and other desktops, so the macOS ⌥ maps to Shift. ⌘ maps to Ctrl everywhere else. Governs R9. (session-settled: user-directed — chosen over Alt like macOS, or accepting both)
- **Bottom drawer, independent of the side panels.** As on macOS, the drawer below the video can be open together with the subtitle timing panel or the episode sidebar. Governs R1.
- **Share the waveform decoder.** It moves from the macOS app into shared code so both platforms use one implementation; macOS behavior must not change. Governs R3.

### Requirements

**Opening**

- R1. **Ctrl+S**, a menu item, and **Open visual timeline** in the subtitle timing panel toggle a drawer below the video. It can stay open alongside the subtitle timing panel or the episode sidebar, and works in a window and in fullscreen.
- R2. The drawer's header names the selected audio track.

**Waveform**

- R3. The drawer draws the selected audio track's waveform, including its audio delay. Sections are decoded with ffmpeg as they come into view, kept while scrolling, with nearby ranges cached and rapid requests coalesced, as on macOS.
- R4. Without audio or without ffmpeg there is no waveform, and manual subtitle adjustment still works.

**Navigation**

- R5. Scrolling pans and Ctrl+scroll zooms continuously around the pointer. **Center on cursor**, **Show selected line** and **Follow cursor** move the view without seeking.
- R6. Dragging the cursor or the waveform scrubs the video. Releasing restores the previous playing or paused state, and Escape returns to the starting position.
- R7. Double-clicking a subtitle block jumps to its corrected start.

**Editing**

- R8. Dragging a block shifts the whole track. Holding Ctrl before dragging shifts that line and every line with the same or a later original start; earlier lines keep their timing. The preview highlights affected blocks and labels the scope.
- R9. Snapping aligns the grabbed line's start or end to the cursor or to detected sound onsets; holding Shift while dragging bypasses it.
- R10. Releasing applies and saves the shift; Escape during a drag cancels it. **Undo shift** restores the preceding correction.
- R11. With the timeline focused, Left/Right shift by 0.1 s, Shift for 0.01 s, and Ctrl limits the shift to the selected line and later ones.
- R12. Shifts keep earlier section corrections and existing drift correction, apply in playback and exports, and restore when the file is reopened. Original subtitle files are never edited.
- R13. Changing the audio or subtitle track, or the file, cancels any drag in progress.

**Motion**

- R14. Opening and closing the drawer follows GTK's standard transition and the desktop's reduced-animation setting.

### Acceptance Examples

- AE1. **Covers R1, R3.** With a video and an external SRT, **Ctrl+S** opens the drawer showing the waveform and subtitle blocks, while the subtitle timing panel stays open on the right.
- AE2. **Covers R8, R10.** Dragging one block 1.5 s right moves every line by 1.5 s; reopening the file keeps it; **Undo shift** restores the previous timing.
- AE3. **Covers R8.** Ctrl-dragging line 40 by −2 s moves lines 40 and later; lines 1–39 keep their timing.
- AE4. **Covers R9.** Dragging a block near a sound onset snaps its start to the onset; with Shift held, it moves freely.
- AE5. **Covers R6.** While playing, dragging the cursor scrubs; releasing resumes playback; pressing Escape mid-drag returns to where the drag started.
- AE6. **Covers R4.** An MKV whose audio cannot be decoded shows no waveform, and Left/Right still shift the subtitles.

### Scope Boundaries

- Visual drift gestures (stretching timing by dragging): deferred on macOS too; drift stays in the part A panel.
- Changes to the macOS drawer's behavior or look.
- Subtitle styling and online subtitle search.

### Dependencies / Assumptions

- Part A (the subtitle timing panel) is implemented first; its panel hosts the **Open visual timeline** button.
- The shared model's visual sync API (`showVisualSubtitleSync`, `applyVisualSubtitleSync`, `undoVisualSubtitleSync`, `canUndoVisualSubtitleSync`) behaves the same on Linux; the planner confirms which macOS pieces are presentation only.
- ffmpeg is available as for part A (bundled in the AppImage, system ffmpeg for source builds).

### Sources / Research

- `docs/guide.md`: "Visual subtitle sync (POC)" and the Keyboard table (⌘S).
- `Sources/Player/VisualSubtitleTimeline.swift` (macOS timeline UI), `Sources/Player/SubtitleWaveformProvider.swift` (macOS decoder, Foundation + ffmpeg).
- `Sources/PlayerCore/VisualSubtitleTiming.swift`: `AudioWaveform` (with `onsets`), `zoomedRange`, `snappedOffset`, `rangeStart`.
- `Sources/PlayerPresentation/PlayerModel.swift`: `showVisualSubtitleSync`, `applyVisualSubtitleSync`, `undoVisualSubtitleSync`.
- `Sources/Player/VisualSubtitleSyncSmokeTest.swift`: macOS smoke checks that describe expected behavior.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **Move the waveform loader into `PlayerCore`, timed by `MainScheduler`.** The decode, cache, coalesce and cancel logic of `Sources/Player/SubtitleWaveformProvider.swift` becomes `PlayerCore/SubtitleWaveformLoader.swift`. It reports waveform, loading and message through callbacks delivered on a `MainScheduler`. It uses `scheduler.schedule(after:)` for the 0.12 s coalescing and `scheduler.perform` for every delivery, instead of `DispatchQueue.main`, because GTK's GLib main loop does not drain the main dispatch queue. Decoding and the 10 s watchdog stay on background queues, and the watchdog stops the process through the shared helper under the existing lock. The arguments, quantization (15 s steps, 60–360 s spans), 0.12 s coalescing, 10 s timeout and messages stay exactly as they are. macOS keeps a thin `ObservableObject` wrapper with the same published properties, so `VisualSubtitleTimeline` does not change. Instantiates R3, R4.
- KTD2. **Stop decoders with the shared child-process helper from part A (KTD6 there).** The loader's cancel and timeout call it, so a superseded or stuck ffmpeg run really ends on Linux. Instantiates R3.
- KTD3. **The timeline is a `GtkDrawingArea` drawn with Cairo, with its interaction logic in a testable type.** `VisualTimelineState` in PlayerGTK owns the visible range, time↔x mapping, block hit-testing, drag scope (whole track or line and later), the live preview offset and the zoom and pan math, and calls `VisualSubtitleTiming.zoomedRange`, `snappedOffset` and `rangeStart`. Committing a drag uses `SubtitleSync` (`offset` for whole-track drags, `shiftFollowing` for Ctrl drags) and `applyVisualSubtitleSync`, as the macOS canvas does. Input comes from `GtkGestureDrag` (blocks, cursor, waveform), `GtkGestureClick` with two presses (jump), `GtkEventControllerScroll` (pan, Ctrl to zoom) and `GtkEventControllerKey` (arrows, Escape). Modifiers are read when the drag starts (Ctrl) and on every motion (Shift bypasses snap). Instantiates R5–R13.
- KTD4. **The drawer is a `GtkRevealer` between the video and the controls.** It is inserted into the player's vertical box (`videoBox`), so it is independent of both side panels. Its header carries the audio track name and the Center on cursor, Show selected line, Follow cursor, Snap and Undo shift controls, with wording copied from `VisualSubtitleTimeline.swift`. It is bound to `showVisualSubtitleSync` and uses the revealer's standard transition, which honors the desktop's animation setting. Instantiates R1, R2, R14.
- KTD6. **The window's capture-phase shortcuts let the timeline's keys through.** `MainWindow` runs the command catalog in the capture phase, so Left/Right, Shift+Left/Right and Escape would seek or leave fullscreen before the timeline sees them. `acceptsKeys` (or the equivalent gate) skips those keys, including the Ctrl variants, while the timeline drawing area has focus or a timeline drag is in progress. This mirrors how editable widgets are already exempt. Instantiates R6, R10, R11.
- KTD5. **In fullscreen, an open drawer keeps the controls visible, like the part A panel.** It joins the same `hideIdleControls` condition, matching macOS, where the drawer's visibility is among the HUDs that hold the controls. Instantiates R1.

### Assumptions

- Cairo drawing of a waveform (one vertical line per pixel column) and up to a few hundred visible blocks is fast enough to redraw on every drag motion on a typical machine.
- A `GtkGestureDrag` on the drawing area can distinguish block, cursor and waveform drags by hit-testing at the press point, as the macOS canvas does in `mouseDown`.

### Risks

| Risk | Mitigation |
|---|---|
| The loader move changes macOS behavior | Its arguments, cache rules and messages are moved verbatim; the macOS wrapper keeps the same published API; the macOS `VisualSubtitleSyncSmokeTest` runs in CI. |
| Drag feel differs from macOS | The interaction rules live in `VisualTimelineState`, with tests for scope, snapping and cancellation. The owner judges the feel in GNOME. |
| A decode outlives a track switch on Linux | The shared stop helper (KTD2) has its own timing test. |

---

## Implementation Units

### U1. Share the waveform loader

**Goal:** one waveform loader in `PlayerCore`, used by macOS unchanged and available to Linux.

**Requirements:** R3, R4; KTD1, KTD2.

**Dependencies:** part A's U1 (the shared stop helper).

**Files:**
- `Sources/PlayerCore/SubtitleWaveformLoader.swift` (new)
- `Sources/Player/SubtitleWaveformProvider.swift` (becomes a wrapper)
- `Tests/PlayerCoreTests/SubtitleWaveformLoaderTests.swift` (new)

**Approach:**
1. Move the decode, buffer and pending logic into the loader, replacing main-queue timing with the scheduler.
2. Stop processes through the shared helper.
3. Turn the macOS provider into a wrapper that forwards to the loader and republishes its callbacks. It keeps `init()` (injecting `RunLoopScheduler.shared`), `load(...)`, `cancel()`, the `waveform`, `loading` and `message` properties, and `decodeRequestCount` (forwarded from the loader), so `VisualSubtitleTimeline` and `VisualSubtitleSyncSmokeTest` compile unchanged.

**Execution note:** write the loader tests before moving the code, against a real ffmpeg on a generated clip, and a fake ffmpeg for cancellation.

**Patterns to follow:** `HistoryStill` (shared, ffmpeg-backed, scheduler-delivered); `ManualScheduler` in tests.

**Test scenarios:**
- A 10 s generated tone with two silent gaps produces a waveform whose `onsets` include the tone starts, at the expected `start` with the audio delay applied.
- A request inside an already decoded buffer returns it without a new decode, and `decodeRequestCount` is unchanged.
- Rapid requests within 0.12 s produce one decode.
- Cancelling while a fake ffmpeg sleeps returns within 2 seconds, and no waveform is delivered.
- No ffmpeg on PATH (and none bundled) gives "FFmpeg is required to show the audio waveform."
- No audio track gives "Choose an audio track to show its waveform."

**Verification:** the new tests pass on Linux; macOS CI (unit tests and the visual sync smoke test) passes.

### U2. Timeline interaction logic

**Goal:** a tested `VisualTimelineState` that holds the timeline's geometry, drag and snapping rules.

**Requirements:** R5, R6, R7, R8, R9, R10, R11, R13; KTD3.

**Dependencies:** none (pure logic), but it is built after U1 in the branch.

**Files:**
- `Sources/PlayerGTK/VisualTimelineState.swift` (new)
- `Tests/PlayerGTKTests/VisualTimelineStateTests.swift` (new)

**Approach:** mirror `SubtitleTimelineCanvas` (`x(_:)`, `time(_:)`, `blocks()`, the drag structs, `handleScroll`, the arrow handling) as platform-free logic, with the Shift-bypass mapping (R9).

**Patterns to follow:** `Sources/Player/VisualSubtitleTimeline.swift` canvas logic; `VisualSubtitleTiming`.

**Test scenarios:**
- Time↔x round-trips across a zoomed range, and hit-testing finds the block under a point.
- Covers AE2. A whole-track drag of +1.5 s commits `offset + 1.5` with shifts unchanged.
- Covers AE3. A Ctrl drag of line 40 by −2 s commits `shiftFollowing(from: start40, by: -2)`, and earlier cues keep their shift.
- Covers AE4. A drag ending within the snap distance of an onset snaps the start to the onset; with Shift held it does not.
- Escape during a drag cancels with no commit; changing the track cancels too (R13).
- Arrow nudges: Left −0.1, Shift −0.01, and Ctrl limits to the selected and later lines.
- Ctrl+scroll zooms around the pointer using `zoomedRange`; plain scroll pans.

**Verification:** the new tests pass.

### U3. The drawer and timeline widget

**Goal:** the visible drawer with waveform, blocks, cursor and controls, wired to the model, the loader and `VisualTimelineState`.

**Requirements:** R1, R2, R3, R5, R6, R7, R10, R11, R12, R14; KTD3, KTD4, KTD5, KTD6.

**Dependencies:** U1, U2, and part A's panel (for **Open visual timeline**).

**Files:**
- `Sources/PlayerGTK/VisualSubtitleDrawer.swift` (new)
- `Sources/PlayerGTK/MainWindow.swift` (insert the revealer; extend `hideIdleControls`; let timeline keys through the capture-phase shortcuts per KTD6)
- `Sources/PlayerGTK/PlayerCommands.swift`, `Sources/PlayerGTK/PlayerMenus.swift` (**Ctrl+S**)
- `Sources/PlayerGTK/SubtitleTimingPanel.swift` (the **Open visual timeline** button)
- `Tests/PlayerGTKTests/PlayerCommandsTests.swift`
- `docs/guide.md` (Linux: Visual subtitle sync paragraph, with Shift for snap bypass)

**Approach:**
1. Build the drawer, the header controls, the drawing area and its controllers, and draw the waveform, blocks, the affected-block highlight with its scope label, and the cursor.
2. Feed the loader with the visible range and the audio delay, and drive scrubbing through the model's existing seek and scrub calls.
3. Add the command, the menu entries and the panel button, then update the guide.

**Patterns to follow:** `EpisodeSidebar` and the part A panel for bridges and controls; the `TimelineSegments` drawing in PlayerGTK for Cairo drawing.

**Test scenarios:**
- **Ctrl+S** toggles `showVisualSubtitleSync`, independently of `showSubtitles` and `showEpisodes`.
- The help list has "Visual subtitle sync" with "Ctrl+S".
- With the timeline focused, the key gate passes Left, Shift+Left, Ctrl+Left and Escape to the timeline instead of seeking or leaving fullscreen. Without focus, they keep seeking.
- Manual (owner): AE1, AE5 and AE6, and the drag feel.

**Verification:** command tests pass; the Linux suite and the graphics check still pass; the owner's manual check passes.

---

## Verification Contract

| Check | Command or action | Proves |
|---|---|---|
| Linux tests | `player-ci:noble` with the `player-build` volume: `scripts/build-linux.sh debug`, `scripts/test-linux.sh`, and `scripts/test-linux-graphics.sh` when present | U1, U2, command logic; AE2–AE4 logic |
| macOS CI | Unit and layout tests, and the visual subtitle sync smoke test, on the combined PR | macOS unchanged by the loader move |
| Manual (owner, GNOME) | Video with an external SRT. Ctrl+S, pan, zoom, scrub, drag whole and Ctrl drag, snap with and without Shift, arrows, Undo, double-click, fullscreen, no-audio file | R1–R14 look and feel, AE1, AE5, AE6 |

---

## Definition of Done

- R1–R14 are met, and AE1–AE6 hold.
- The Linux suite passes in the image; the combined PR with part A is open and its CI (Linux and macOS) is green.
- `docs/guide.md` documents visual subtitle sync on Linux.
- No experimental or abandoned code from approaches that did not pan out remains in the diff.
