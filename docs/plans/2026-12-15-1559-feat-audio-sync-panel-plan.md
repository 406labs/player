---
title: Audio Sync Panel - Plan
type: feat
date: 2026-12-15
topic: audio-sync-panel
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Audio Sync Panel - Plan

## Goal Capsule

- **Objective:** Someone watching a file whose sound is early or late can see how far off it is and correct it, usually in one movement.
- **Means:** a panel below the video where the audio waveform is dragged to match the current picture, built on the waveform and timeline that visual subtitle sync already has (KTD1, KTD2).
- **Product authority:** issue #29 (`406labs/player`) and the decisions below.
- **Execution profile:** one pull request from `feat/audio-sync-panel` to `main`, closing #29. Recheck open pull requests for #29 before implementing and before opening it. PR #101 also edits `Player.qml`, `main.cpp` and `CMakeLists.txt`, so expect small conflicts if it merges first.
- **Stop conditions:** stop and ask if sharing the timeline would change how visual subtitle sync looks or behaves, or if changing the audio offset while paused moves the picture.
- **Finishes and ships:** the implementing agent tests on Linux and Windows x64, opens the pull request and watches CI. It never merges. The owner checks how dragging feels on a real desktop.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: changed R1 (the panel is for videos only, because audio-only files gained their own screen after the requirements were written), R5 (dragging holds playback) and R7 (a click seeks), all confirmed by the user on 2026-12-16. The deferred questions are resolved in the Planning Contract.

### Summary

Player gains an **Audio sync** panel below the video. It shows the selected track's waveform and a line for the current picture. The user pauses on a recognizable moment, such as a door slam, and drags the waveform until that sound sits on the line. The panel also has fine steps, the current offset and a reset.

### Problem Frame

Audio timing can already be changed in 0.1 s steps from the audio menu or with **Shift+[** and **Shift+]**. The menu shows the offset and resets it, each track keeps its own value, and subtitles aren't affected. So the basic form of every criterion in #29 exists today.

What's missing is a way to see the error. The user nudges, listens, and nudges again, with no sign of how far the sound is from the picture, and the menu covers part of the video meanwhile. A 0.1 s step is also too coarse for lip sync. The original Swift app had the same controls, so this is a new feature and not a port.

### Key Decisions

- **A visual panel.** Seeing the sound next to the picture is what the current controls lack. Governs R1, R3, R4. (session-settled: user-approved — chosen over a simple panel with finer steps and no waveform, or closing #29 as already met: only the waveform shows how far to move)
- **The waveform moves and the picture stays.** The user matches a sound to the frame on screen, so that frame must not change while dragging. Governs R4, R5. (session-settled: user-approved — stated in the confirmed scope)
- **One bottom panel at a time.** Audio sync, visual subtitle sync and clip export use the same space. Governs R2. (session-settled: user-approved — stated in the confirmed scope)
- **Videos only.** An audio-only file has no picture to match and now shows a visualizer instead. Governs R1. (session-settled: user-approved — chosen over offering the panel for every file)
- **Audio and subtitles stay independent,** as #29 asks. Subtitles already matched to the sound may need their own correction afterwards. Governs R9.
- **Offsets stay per file and per track.** The next episode starts at zero even when it has the same error. Governs R10. (session-settled: user-approved — chosen over carrying the offset across a series)

### Requirements

**Opening**

- R1. The audio menu, the main menu and a new keyboard shortcut toggle the panel below the video, in a window and in fullscreen. It stays open during playback, closes when another file opens, and is unavailable for audio-only files and in picture in picture.
- R2. Opening the panel closes visual subtitle sync or clip export, and opening either of those closes it.

**Matching sound to picture**

- R3. The panel names the selected audio track and shows its waveform with the current offset applied, with a line at the current position.
- R4. Dragging the waveform moves the sound earlier or later against the line. The panel shows the resulting offset during the drag.
- R5. The new offset takes effect when the drag ends. Escape during a drag restores the previous one, and the picture stays on the same frame throughout. If the video was playing, it pauses for the drag and then continues.
- R6. While dragging, the start of a loud sound snaps to the line when it comes close. Snapping can be turned off, or bypassed for one drag with the modifier that visual subtitle sync uses.
- R7. The waveform can be panned, zoomed and set to follow playback with the same gestures and controls as visual subtitle sync. A click without a drag seeks to that point.

**Fine adjustment**

- R8. Buttons and the Left and Right keys move the sound by 0.1 s or 0.01 s. The panel always shows the offset, and **Reset** returns it to zero.

**Saving and existing controls**

- R9. Changing the audio offset never changes subtitle timing.
- R10. The offset is saved for the file and track as it is today. Switching tracks shows that track's waveform and offset.
- R11. The audio menu's timing controls and **Shift+[** and **Shift+]** keep working, and the open panel reflects their changes.
- R12. With no audio track selected, or when the waveform can't be read, the panel says why. If a track is selected, the controls in R8 still work.

### Key Flows

- F1. Correct late audio
  - **Trigger:** the user notices that sound arrives after the picture.
  - **Steps:** open the panel; pause on the frame where a sound should happen; drag its peak back to the line; play to check; adjust with the fine steps if needed.
  - **Outcome:** sound and picture match, and the offset is saved for that file and track.
  - **Covered by:** R1, R3, R4, R5, R6, R8, R10

### Acceptance Examples

- AE1. Matching a late sound
  - **Covers R4, R5, R10.**
  - **Given:** the offset is 0.00 s and the video is paused at 10.0 s, where a door slams. Its sound is drawn at 10.4 s.
  - **When:** the user drags that peak to the line and releases.
  - **Then:** the offset reads -0.40 s, the sound plays at 10.0 s, and reopening the file restores -0.40 s.
- AE2. Cancelling a drag
  - **Covers R5.**
  - **Given:** the offset is +0.20 s.
  - **When:** the user drags the waveform and presses Escape before releasing.
  - **Then:** the offset and the waveform return to +0.20 s and the panel stays open.
- AE3. Independent subtitles
  - **Covers R9.**
  - **Given:** subtitles have a +0.50 s delay.
  - **When:** the user moves the audio to -0.40 s.
  - **Then:** the subtitle delay is still +0.50 s.
- AE4. Switching tracks
  - **Covers R10.**
  - **Given:** track 1 is at -0.40 s and track 2 has never been adjusted.
  - **When:** the user switches to track 2 with the panel open.
  - **Then:** the panel shows track 2's waveform at 0.00 s, and returning to track 1 shows -0.40 s.

### Scope Boundaries

- Detecting the right offset automatically.
- Applying an offset to a whole series or folder.
- Correcting drift, where the error grows during the file.
- An undo button. The panel always shows the offset, so the user can set it back.
- A button that replays the moment just adjusted. The normal seek controls cover it.
- Changing how audio timing affects clip export.

### Dependencies / Assumptions

- The waveform, its loud-sound detection and its 0.01 s resolution already exist for visual subtitle sync, and offsets are saved with two decimals.
- The panel behaves the same on Linux, Windows and macOS. macOS and Windows ARM can be checked only in CI.
- No report says how often users meet unsynchronized audio. #29 is the only request.

### Sources / Research

- `src/desktop/VisualSubtitleDrawer.qml`: the panel whose layout, gestures and snapping this one follows.
- `src/desktop/SubtitleSync.cpp` (`waveform`, `decodeWave`, `peaks`, `snap`): waveform loading with the audio offset applied, and loud-sound detection.
- `src/desktop/Playback.cpp` (`setDelay`, `applyTiming`) and `src/desktop/PlaybackStore.cpp` (`audioDelayByTrack`): how offsets are applied and saved.
- `src/desktop/Tools.qml`: the current audio timing controls.
- `src/desktop/Player.qml`: how the bottom panels open, close and share space.
- `src/desktop/Segments.cpp`: intro and outro ranges also move with the audio offset.
- `src/desktop/MediaExtraction.h`: the shared, cancellable ffmpeg helper the waveform already uses.
- `src/desktop/AudioPresentation.qml` and the `hasVideo` check in `Player.qml`: the audio-only screen.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **Move the waveform out of `SubtitleSync` into its own class,** `AudioWaveform`, which holds the request, cache, peaks and loud-sound starts. `SubtitleSync` and the new panel each own an instance, so closing one never cancels the other's work. (session-settled: user-approved — chosen over copying the code: every fix would be needed twice)
- KTD2. **Share one timeline component,** `WaveTimeline.qml`, with the ruler, waveform, position line, pan, zoom and follow. Visual subtitle sync adds its lines on top, and the audio panel adds its drag. Covers R7. (session-settled: user-approved — same choice as KTD1)
- KTD3. **Store the waveform in source time** and apply the offset only when drawing. Today a change of offset clears the cache and decodes again, which would blank the waveform after every drag or nudge.
- KTD4. **Preview a drag in the interface only.** The drag redraws the waveform and the offset text. `Playback::setDelay(true, …)` runs once, on release, so cancelling has nothing to undo in the player. Covers R4, R5.
- KTD5. **Hold playback for a drag without seeking.** `beginScrub()` and `endScrub()` can't be reused: `endScrub()` seeks and shows seek feedback, which could change the frame. Add a hold and release pair to `Playback` that only pauses and restores the previous state. While it is active, play/pause and frame stepping are ignored, as play/pause already is during a scrub. Opening another file clears it without resuming. Covers R5.
- KTD6. **Snap to the current position.** The candidate is the loud-sound start nearest the position after the offset and the drag, within 8 px, which is the tolerance visual subtitle sync uses. Covers R6.
- KTD7. **Ctrl+Shift+S opens the panel** (Command+Shift+S on macOS). No existing shortcut uses it, and it sits next to Ctrl+S for visual subtitle sync. Covers R1.
- KTD8. **Load a full visible range on either side before a drag, and limit a drag to that distance.** Visual subtitle sync reuses a buffer until only a quarter of the visible range is left beyond the edge, so a drag there could pull in a blank waveform. `AudioWaveform` takes this margin from its owner: a quarter for subtitles, as today, and a full range for the audio panel. The preview then needs no decode. Covers R4.

### High-Level Technical Design

```mermaid
flowchart TB
  MX[MediaExtraction: ffmpeg] --> AW1[AudioWaveform]
  MX --> AW2[AudioWaveform]
  AW1 --> SS[SubtitleSync]
  SS --> VS[VisualSubtitleDrawer]
  AW2 --> AD[AudioSyncDrawer]
  WT[WaveTimeline: ruler, waveform, pan, zoom, follow] --> VS
  WT --> AD
  AD -->|on release, buttons, keys| PB[Playback.setDelay]
  PB -->|audioDelay| AD
  PB --> ST[Saved per file and track]
```

A drag has these states:

```mermaid
stateDiagram-v2
  [*] --> Idle
  Idle --> Pressed: press on the waveform
  Pressed --> Idle: release under 3 px, seek there
  Pressed --> Dragging: move 3 px, hold playback
  Dragging --> Dragging: move, redraw with the preview offset
  Dragging --> Idle: release, save the offset and restore playback
  Dragging --> Idle: Escape, track or offset change, panel closes; restore playback
```

### Assumptions

- Changing mpv's `audio-delay` while paused leaves the picture on the same frame. U3 checks it with the frame number drawn in the test video.

---

## Implementation Units

### U1. Waveform as its own class

- **Goal:** the waveform can be used without `SubtitleSync` and survives a change of offset.
- **Requirements:** R3, R12; KTD1, KTD3, KTD8.
- **Dependencies:** none.
- **Files:** `src/desktop/AudioWaveform.h`, `src/desktop/AudioWaveform.cpp` (new); `src/desktop/SubtitleSync.h`, `src/desktop/SubtitleSync.cpp`, `src/desktop/CMakeLists.txt`, `src/desktop/smoke.sh`, `src/desktop/Smoke.cpp`; `src/desktop/AudioSyncChecks.inc` (new).
- **Approach:** move `waveform`, `decodeWave`, `peaks`, the cache and its messages. `SubtitleSync` keeps its current QML interface and forwards to its instance. Its `snap` asks the waveform for nearby sound starts with the offset applied.
- **Execution note:** write the checks below for visual subtitle sync first and see them pass on the current code. The existing checks can't prove the move: their video is silent, and every line drag holds Alt, so none of them snaps to a sound.
- **Test video:** a new file in its own folder with the frame-number blocks, two audio tracks, a text subtitle track, and short loud bursts at known times, including 6.40 s on track 1. `AudioSyncChecks.inc` runs at the end of the smoke test, after the History and audio-history checks, because opening this file adds a History group and changes the remembered tracks. The checks select their tracks explicitly.
- **Test scenarios:**
  - The existing checks for decoding, an empty range and returning to buffered audio pass unchanged.
  - Before and after the move, visual subtitle sync shows peaks at the burst times with an offset of 0 and of +0.20 s, and a line dragged near a burst without Alt snaps to it.
  - With a decoded range on screen, changing the audio offset from 0 to +0.20 s moves the peaks by 0.20 s at once, with no "Reading audio…" message.
  - Switching audio tracks drops the old track's waveform and decodes the new one.
- **Verification:** visual subtitle sync passes its checks with no change to their expectations.

### U2. Shared timeline component

- **Goal:** both panels draw and navigate the timeline with the same code.
- **Requirements:** R3, R7; KTD2.
- **Dependencies:** U1.
- **Files:** `src/desktop/WaveTimeline.qml` (new); `src/desktop/VisualSubtitleDrawer.qml`, `src/desktop/CMakeLists.txt`.
- **Approach:** the waveform's height comes from its container, since only the subtitle drawer needs room for lines. Move the ruler, waveform canvas, position line, focus border, wheel handling and the `origin`, `span`, pan, zoom, center and follow logic. Subtitle lines, search, undo and export stay in the subtitle drawer. Keep the object names and drawer properties the checks read (`subtitleTimeline`, `waveformCue`, `cueTop`, `origin`, `span`).
- **Test scenarios:**
  - The existing checks for Ctrl+scroll zoom, trackpad pan, zoom around the pointer, follow and dragging a line pass unchanged.
  - Captures of the subtitle drawer before and after match at 1120 px and at a narrow width, apart from the moving position line.
- **Verification:** the subtitle drawer looks and behaves as before.

### U3. Audio sync panel

- **Goal:** the user can match sound to picture by dragging, and adjust finely.
- **Requirements:** R3, R4, R5, R6, R7, R8, R9, R10, R11, R12; F1; AE1, AE2, AE3, AE4; KTD3, KTD4, KTD5, KTD6, KTD8.
- **Dependencies:** U1, U2.
- **Files:** `src/desktop/AudioSyncDrawer.qml` (new); `src/desktop/Playback.h`, `src/desktop/Playback.cpp`, `src/desktop/main.cpp`, `src/desktop/Player.qml`, `src/desktop/AudioSyncChecks.inc`, `src/desktop/CMakeLists.txt`.
- **Approach:** add the drawer, its shortcut and Escape handling to `Player.qml` here, so the checks can open it; U4 adds the other entry points and the sharing rules. Follow the subtitle drawer's header and style, with the waveform filling the space its lines use there. The header names the track. Controls are Center, Follow, Snap, −0.1, −0.01, +0.01, +0.1 and Reset, with the offset always visible.
- **Small windows:** the subtitle drawer hides its footer below 165 px, so the offset and the R12 message go in the header or control row and stay visible at every size. When width runs out, labels become icons first, then Center, Follow and Snap are hidden. The four steps and Reset stay.
- **Dragging:** Alt bypasses snapping for one drag. Dragging is disabled when no waveform is loaded, while the buttons keep working if a track is selected.
- **Test scenarios:** use the video from U1. Mouse presses and Alt work through the existing helper. The headless window doesn't dispatch shortcuts, so give the Escape `Shortcut` an object name. The checks find each named `Shortcut`, confirm it is enabled with the expected keys and call `activated`, as they do for Ctrl+S.
  - Covers AE1. Paused at 6.00 s, dragging the 6.40 s burst near the line and releasing gives -0.40 s in the panel, in mpv's `audio-delay` and after reopening the file. The frame number doesn't change.
  - Covers AE2. From +0.20 s, dragging and pressing Escape leaves +0.20 s everywhere and the panel open.
  - Covers AE3. With subtitles at +0.50 s, moving the audio to -0.40 s leaves them at +0.50 s.
  - Covers AE4. Switching to track 2 shows its waveform at 0.00 s, and switching back shows -0.40 s.
  - Dragging while playing pauses, then resumes on release and after Escape. Dragging while paused stays paused. Play/pause during the drag does nothing.
  - Zoomed in and panned, a drag of one full visible range shows waveform throughout and goes no farther.
  - In a short window and a narrow one, the offset, the steps and Reset stay visible, and so does the message when there is no audio track.
  - With Snap off, or with Alt held, the offset is the dragged distance and not the snapped one.
  - A click without a drag seeks to that time and leaves the offset alone.
  - Left and Shift+Right on the focused waveform change the offset by -0.10 s and +0.01 s. Reset returns it to 0.00 s.
  - Changing the offset with the audio menu or Shift+[ updates the open panel. If it happens during a drag, the drag is cancelled.
  - With no audio track, the panel says so and the adjustment buttons are disabled.
- **Verification:** the checks pass with the real ffmpeg and mpv in the Linux container.

### U4. Opening, closing and menus

- **Goal:** the panel is reachable and shares the space below the video.
- **Requirements:** R1, R2, R11; KTD7.
- **Dependencies:** U3.
- **Files:** `src/desktop/Player.qml`, `src/desktop/Tools.qml`, `src/desktop/DesktopMenus.cpp`, `src/desktop/Shortcuts.qml`, `src/desktop/AudioSyncChecks.inc`.
- **Approach:** include the new panel's motion wherever the subtitle and clip ones set the drawer height, editing state and controls visibility, and close the others when one opens. Add **Audio sync…** to the audio menu and the context menu, and a checkable **Audio Sync** to the View menu. The drawer uses the subtitle drawer's height rule, so switching between them doesn't resize the video. Escape cancels a drag first, then closes the panel, as it does for visual subtitle sync.
- **Test scenarios:**
  - The shortcut opens the panel below the controls without changing the video surface size during the animation, and closes it again.
  - Opening audio sync closes visual subtitle sync. Opening visual subtitle sync or clip export closes audio sync.
  - Opening another file or entering picture in picture closes it.
  - In fullscreen it opens, controls stay visible, and Escape closes it before leaving fullscreen.
  - With an audio-only file open, the shortcut and the menu entries are disabled.
- **Verification:** every entry point opens the same panel and reports its state correctly.

### U5. Documentation

- **Goal:** users can find and understand the panel.
- **Requirements:** R1, R8.
- **Dependencies:** U4.
- **Files:** `src/desktop/README.md`, `src/desktop/PARITY.md`.
- **Approach:** add the shortcut to the table and a short section next to Visual Subtitle Sync. It covers pausing, dragging, fine steps and that each file and track keeps its own offset. Release notes are written when a version is prepared.
- **Test expectation:** none, documentation only. Check each instruction against the built app.

---

## Verification Contract

| Check | How | Covers |
|---|---|---|
| Linux build, CTest and `smoke.sh` under Xvfb | `player-qt-ci:26.04` with the `player-qt-build` volume, repository mounted read-only, no package installs | U1–U4 |
| Look of the panel | captures at 1120 px, a narrow width and a short window, in light and dark | U2, U3 |
| New checks can fail | remove snapping, cancelling and the playback hold one at a time and see the matching check fail | U3 |
| Windows x64 | `~/.local/share/player-windows/ci.sh` on the implementing machine, all three steps | U1–U4 |
| macOS and Windows ARM | the `Player desktop` workflow on the pull request | U1–U4 |
| Feel of dragging, and sound matching the picture | the owner, with a real file on a desktop | U3 |

## Definition of Done

- R1–R12 work and AE1–AE4 have passing checks.
- Visual subtitle sync passes its existing checks with their expectations unchanged.
- Linux and Windows x64 pass locally, and all CI jobs pass on the pull request.
- The README describes the panel and its shortcut.
- No abandoned code or test-only hooks remain in the diff.
- The pull request closes #29 and says what wasn't tested on real hardware. It isn't merged by the agent.
