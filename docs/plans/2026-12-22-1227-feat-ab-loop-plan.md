---
title: A-B Loop - Plan
type: feat
date: 2026-12-22
topic: ab-loop
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# A-B Loop - Plan

## Goal Capsule

- **Objective:** Someone watching or listening in Player can repeat any passage of the current file, with or without subtitles, without seeking back by hand each time, and can tune where the passage starts and ends.
- **Means:** `L` cycles the loop, mpv's own A–B loop repeats the passage, and Player owns the marking, the seek rules and the timeline handles (KD1, KD2, KTD1, KTD2).
- **Product authority:** issue #194 (`406labs/player`), Carlos's `L` proposal in its comments, and the decisions below.
- **Execution profile:** one pull request from `feat/ab-loop` (worktree `player-wt/ab-loop`, branched from `origin/main`) to `main`, closing #194. On 2026-12-22 no open pull request references #194. Carlos's PR #206 (update checks in History) also edits `src/desktop/Player.qml` and `src/desktop/Smoke.cpp`; if it merges first, rebase and rerun smoke. Recheck open pull requests for #194 and for these files before implementing and again before opening the pull request, since Carlos works on the same issue list.
- **Stop conditions:** stop and report if dragging a loop handle cannot be made to coexist with timeline scrubbing, presses on bookmark markers and the hover card (KD2), if Carlos opens a pull request for #194, or if mpv's loop and the Player-side fallback in KTD7 both fail to return to A on some CI platform.
- **Finishes and ships:** the implementing agent tests on Linux (container) and Windows x64 (VM), opens the pull request and watches CI. It never merges. The owner tries `L`, the handles and the menus on a real desktop.
- **Open blockers:** none. Q1–Q4 were closed by the owner on 2026-12-22 (see Outstanding Questions).

---

## Product Contract

Product Contract preservation: Requirements, Key Decisions and Acceptance Examples unchanged from the brainstorm, except where the owner's answer to Q4 (2026-12-22) changed KD2, R7, AE4 and U5 to a fine, relative drag. The three "Deferred to Planning" questions are resolved in KTD9–KTD11. The mpv dependency note now records the versions planning found.

### Summary

The `L` key cycles through the loop: the first press marks A, the second marks B and starts repeating, the third clears it. While the loop is active, the timeline highlights the passage and its two ends can be dragged to adjust it. Seeking outside the passage or opening another file clears the loop.

### Problem Frame

People learning a language replay a line several times to catch it, and people practising music or dance replay a longer passage many times. Today both have to seek back by hand on every pass, which breaks the flow and lands at a slightly different point each time. Both uses matter equally, so the quick keyboard flow and precise adjustment both have to work.

### Key Decisions

- KD1. **`L` drives the whole cycle (mark A, mark B, clear).** One key keeps the common case to three presses and needs no modal panel. Governs R1-R4. (session-settled: user-approved — Carlos's three-step `L` proposal on #194, kept when the user chose to serve phrase repetition and music practice equally.)
- KD2. **Ends are tuned by dragging them on the timeline, not with extra keys.** Reuses the timeline's existing markers and range drawing and adds no shortcuts beyond `L`. Governs R6, R7. (session-settled: user-directed — chosen over keyboard nudges of ±0.1 s/±1 s, both drag and keys, and re-marking an end with Shift+L.) The drag is fine and relative: pressing a handle and moving the pointer moves that end about 0.1 s per pixel from where it was, it never jumps to the pointer's absolute position, and the end's time shows while dragging. (session-settled: user-directed — Q4, chosen over absolute dragging and over absolute dragging with Shift for a fine mode.)
- KD3. **Seeking outside the passage clears the loop.** Jumping elsewhere signals the person wants to carry on watching normally. Governs R8. (session-settled: user-directed — chosen over keeping the loop and returning to A at B, and over snapping any outside seek back to A.)
- KD4. **The loop is a playback mode like trimming a clip.** While it is active, intro/outro auto-skip and the end-of-file prompt stay out of the way, as they already do during clip trimming. Governs R10, R11.
- KD5. **The loop is per session and per file.** It is not saved to History or restored on reopen. Governs R9, R12.

### Requirements

**Marking and clearing**

- R1. Pressing `L` with no loop marks A at the current playback position and shows a brief notice with A's time.
- R2. Pressing `L` again marks B at the current position and starts the loop; playback continues and returns to A each time it reaches B.
- R3. Pressing `L` while the loop is active clears it and playback continues normally from where it is.
- R4. If B would be at or before A, B is not set, A stays marked, and a notice says to choose an end after the start (as clip export does for its range).
- R5. Marking and clearing also appear as commands in the Playback menu of the menu bar and in the right-click menu on the video, labelled for the next step of the cycle.

**Seeing and adjusting the passage**

- R6. While A is marked, the timeline shows a marker at A; while the loop is active, it shows the A–B passage highlighted with a handle at each end, alongside existing bookmarks and intro/outro cutouts.
- R7. Dragging either handle moves that end by about 0.1 s per pixel of pointer movement, relative to where the end was when pressed, and shows the end's time while dragging; the passage keeps A before B, and the loop keeps running with the new ends.
- R8. While the loop is active, any seek to a point outside the passage (arrow keys, the timeline, chapter or bookmark jumps, Jump to time) clears it and shows a brief "Loop cleared" notice; seeks inside the passage keep it. While only A is marked, seeking past A keeps it, so the person can skip ahead to mark B, and seeking before A clears it.

**Interaction with the rest of playback**

- R9. Opening another file, stepping to the next or previous episode, or returning to History clears the loop and any pending A.
- R10. While the loop is active, intro/outro auto-skip does not fire inside the passage.
- R11. A loop whose B is at or near the end of the file keeps repeating and never triggers the "Load the next file?" prompt or automatic next-file loading.
- R12. Progress keeps saving as usual while looping, so the resume point is wherever playback was inside the passage.
- R13. `L` and the loop work for video and audio-only files, in fullscreen and picture in picture. In the mini player, which has no timeline, `L` works with notices only.

**Discoverability**

- R14. The keyboard shortcut sheet and `docs/guide.md` (the macOS keyboard table and the Linux keyboard paragraph) describe `L` and the drag-to-adjust behavior.

### Acceptance Examples

- AE1. **Covers R1, R2, R3.** Given a video playing at 1:00, when the person presses `L`, then at 1:08 presses `L` again, then playback returns to 1:00 each time it reaches 1:08; a third `L` lets it play past 1:08.
- AE2. **Covers R8.** Given A at 1:00, when the person presses → to reach 1:10 and then `L`, then the loop runs from 1:00 to 1:10. If they had instead pressed ← to reach 0:50, A would be cleared and `L` would mark a new A at 0:50.
- AE3. **Covers R4.** Given A at 1:00 and playback paused at 1:00, when the person presses `L`, then no loop starts, A stays, and the notice asks for an end after the start.
- AE4. **Covers R7.** Given a loop from 1:00 to 1:08, when the person presses the B handle and drags it 40 px to the right, then B moves to about 1:12 whatever the file's length, the time shows during the drag, and playback now returns to 1:00 at 1:12; dragging A past B is not possible.
- AE5. **Covers R8.** Given a loop from 1:00 to 1:08, when the person presses → (seek 10 s) at 1:03, then playback lands at 1:13, the loop is cleared, and "Loop cleared" shows. Pressing ← at 1:07 to land at 0:57 also clears it.
- AE6. **Covers R10, R11.** Given an episode whose outro starts at 21:30 and auto-skip on, when the person loops 21:40 to the last second of the file, then the outro is not skipped and the next-file prompt never appears while the loop runs.
- AE7. **Covers R9.** Given an active loop, when the person presses N to load the next episode, then the new episode plays without a loop and the timeline shows no handles.

### Scope Boundaries

- Keyboard shortcuts to nudge A or B, and re-marking a single end, are not included (KD2).
- No repeat count, pause between passes, or speed change per pass.
- Loops are not saved per file, listed in History, or shared with bookmarks.
- Clip export keeps its own range; marking a loop does not set the clip range or the reverse.
- Searching dialogue across episodes (#180) and exporting the current subtitle line (#182) are separate issues.
- The loop is not drawn on the sync drawer's waveform timeline or in the clip editor's thumbnail timeline.
- Considered and not built: a minimum loop length when marking. R4 only rejects B at or before A, and mpv repeats even a very short passage without harm. A report of a loop too short to hear would change this.

### Dependencies / Assumptions

- Player turns off mpv's default key bindings (`src/desktop/Playback.cpp`, `addDeck`), so mpv's own `l` binding cannot interfere.
- Player already requires mpv 0.38 or later (`src/desktop/update/prepare-appimage.sh`). The CI container and the AppImage use mpv 0.41; macOS (Homebrew) and Windows (MSYS2) take the current release. All of these have the `ab-loop-a` and `ab-loop-b` properties that KTD1 uses. The smoke checks run on every CI platform and prove the return to A there.

### Outstanding Questions

All four were closed by the owner on 2026-12-22.

Open since the sleep timer (PR #212) merged, for the owner:

- Q5. A minute timer's fade is an audio filter timed on the file's clock from where it starts. When mpv returns to A during those 5 s, the passage plays at full volume again and the fallback stops playback abruptly about 7 s after the fade began. A return made through `seekTo` (Player's own fallback, or the resume at A) restarts the fade from A instead. Should the loop keep the fade going across mpv's return, for example by clearing the loop when the fade starts? Partly settled on PR #213: when Player itself returns the loop at the end of the file after a minute timer has expired, the file completes instead and the timer stops playback, since each return through `seekTo` would start the fade and its fallback over. mpv's own return is still open.
- Q6. A file timer ("after this file") counts files that play to their end, which a running loop never does, and its fade over the last 5 s of the file plays on every pass of a loop that covers them. Should a running loop hold the timer off, as it does today, or should the timer end the loop?

- Q1. Closed: default kept. Opening the clip editor clears the loop, and `L` does nothing while the editor is open (KTD8).
- Q2. Closed: default kept. Frame stepping with `,` and `.` keeps the loop even when the step lands outside the passage (KTD4).
- Q3. Closed: default kept. A seek that clears a pending A (only A marked) also shows "Loop cleared" (KTD10).
- Q4. Closed: relative, fine drag. Absolute dragging was coarse on long files (about 4.5 s per pixel on a 45-minute episode with a 600 px track). Dragging a handle now moves its end about 0.1 s per pixel from where it was when pressed, and the end's time shows while dragging (KD2, R7, AE4, KTD6, U5).

### Sources / Research

- `src/desktop/Player.qml` (`Keys.onPressed` and the single-letter `Shortcut`s near the end) and `src/desktop/Navigation.qml`: existing single-letter shortcuts; `L` is unbound.
- `src/desktop/Timeline.qml`: intro/outro cutouts (`track.runs`), bookmark markers and the hover card; `src/desktop/ControllerRail.qml` hosts the only `Timeline`.
- `src/desktop/ClipExport.cpp` (`markStart`, `markEnd`, `toggle`): the existing start/end marking and the "Choose an end after the clip start" notice.
- `src/desktop/Segments.cpp` (`Segments::update`): auto-skip already waits while `clipEditing`.
- `src/desktop/Playback.cpp`: `resetMedia()` emits `mediaChanging()`, `seekTo()` is the single seek path, `finishPlayback()` handles end of file and the next-file prompt, `updateBlend()` prepares crossfades.
- `src/desktop/FeedbackCard.qml` and `src/desktop/MiniPlayerControls.qml`: notice card and the mini player's own notice handling.
- `docs/guide.md` (macOS keyboard table and the Linux "Keyboard and menus" paragraph) and `src/desktop/README.md` (shortcut table).

---

## Planning Contract

### Key Technical Decisions

- KTD1. **mpv's own A–B loop repeats the passage.** Player sets `ab-loop-a` and `ab-loop-b` on the open file's mpv handle once both ends exist, and resets both to `no` when the loop clears. mpv seeks back exactly and handles B at the end of the file itself, without a frame of Player's event loop in between. A return driven by Player from `time-pos` would lag by one observation and race the end-of-file handling. Player remembers which handle it set, so a crossfade deck switch or a new file never leaves a stale loop on a deck. Governs R2, R7, R11; instantiates KD1, KD4.
- KTD2. **A pending A lives only in Player.** mpv treats a lone `ab-loop-a` as "loop from A to the end of the file", which R1 does not ask for. Player sets no mpv property until B is marked. Governs R1, R8.
- KTD3. **A new `ABLoop` object owns the loop.** It is a `QObject` member of `Playback`, like `Navigation`, with `start`, `end` and `stage` properties and `cycle()`, `clear()`, `adjust()` and `finishAdjust()` methods. QML sees it as the `abLoop` context property. The rules that do not need mpv (next step of the cycle, the R4 check, whether a seek target keeps the loop, drag clamping) sit in a small value type that a CTest unit test covers without starting mpv. Governs R1–R4, R7, R8.
- KTD4. **`Playback::seekTo` is where R8 is judged.** Every user seek passes through it: arrow keys, the rail buttons, the timeline, chapters, bookmarks, Jump to time, media keys and MPRIS. The check skips three cases:
  - seeks during a timeline drag, since `endScrub` calls `seekTo` with the final position once scrubbing ends;
  - seeks the loop makes itself (KTD6, KTD7);
  - the seek `togglePause` makes after end of file. With a loop or a pending A it goes to A, which keeps the loop by the rule in KTD5, so no exemption is needed (PR #213 review).

  Frame steps do not go through `seekTo`, so they keep the loop (Q2). The check runs before mpv is told to seek. Governs R8; instantiates KD3.
- KTD5. **One rule decides whether a seek keeps the loop.** With the loop active, a target in [A, B] keeps it. With only A marked, a target at or after A keeps it. Any other target clears it. Comparisons allow 50 ms, so a seek that lands exactly on A or B still counts as inside. Governs R8.
- KTD6. **Dragging a handle updates mpv live and fixes the position on release.** During a drag, the dragged end moves 0.1 s per pixel of horizontal pointer movement from its value at press (KD2, Q4), clamped to keep A at least 0.1 s before B and inside the file, and mpv's property follows. Where a loop shorter than 0.1 s sits at the start or end of the file, the gap shrinks to the room the file leaves on the dragged side, so both bounds stay valid (PR #213 review). On release, if the playhead is now outside the passage, Player seeks to A without clearing the loop. Without that seek, a playhead left after a new B would run to the end of the file, because mpv only loops when playback crosses B. Governs R7.
- KTD7. **A fallback at end of file, built only if needed.** The AE6 smoke check runs on every CI platform and fails if mpv does not loop when B is at the end of the file. Only then does `finishPlayback` get a branch that, when the loop is active and mpv reports end of file, seeks to A and keeps playing instead of completing. The pull request then names the platform that needed it. Governs R11.

  Added after review on PR #213, all under R11 and KD4:
  - Play after mpv reports end of file starts at A whenever the loop is active or A is pending, not at 0. On a 24 fps file mpv reports end of file a frame before a B marked while paused.
  - Resuming while paused at or past B seeks to A through `seekTo` before unpausing. mpv would only loop on crossing B, and its own return could leave Player's position on B while an earlier seek was still settling.
  - With only A marked, end of file neither completes the file nor shows the prompt nor opens the next file, under any completion policy. Playback pauses at the end, `L` can mark B there, and Play starts again from A. mpv's loop properties stay unset until B exists (KTD2). A sleep timer that is fading out, or whose last file this is, still stops playback there as it did before the loop existed.
- KTD8. **The loop stays out of the way of clip trimming, auto-skip and crossfade.** These modes each change position on their own, so they cannot share playback with the loop:
  - opening the clip editor clears the loop, and `L` is disabled while it is open (Q1);
  - `Segments::update` does not auto-skip while the loop's stage is not off, so a pending A survives playback into an intro or outro until B is marked;
  - `Playback::updateBlend` drops the prepared next track while the stage is not off, as it does while `clipEditing`. Otherwise a crossfade would open the next track and clear a pending A before B could be marked.

  Governs R10, R11; instantiates KD4.
- KTD9. **Timeline drawing.** The passage is a band in the accent color at about 35% opacity, 3 px taller than the track above and below, drawn between the track and the thumb. The extra height keeps its edges visible over the played part of the track, which is already solid accent. It sits over intro/outro cutouts and does not replace them. The A marker and both handles are 2 px accent bars that extend 4 px above and below the track. While only A is marked, its marker takes no input, and a press on it scrubs like the rest of the track. Handles exist only while looping. Each has a 12 px wide hit area centered on its bar, stacked above the slider. When the two bars are less than 12 px apart, the hit areas split at the passage midpoint and extend outward, so A takes presses left of the midpoint and B takes presses right of it. A press on a handle drags that end and never starts a scrub. A press elsewhere, including on a bookmark marker, which has no input of its own, still scrubs. When the thumb sits on a handle, the handle wins. The handles take `Qt.SizeHorCursor`. Resolves the deferred question on handle look and hit area.
- KTD10. **Notices.** All use a new `loop` glyph through `indicatorRequested`, so the card and the mini player get the same signal:
  - "Loop start · 1:00" when A is marked;
  - "Looping 1:00–1:08" when B is marked;
  - "Loop cleared" when `L` clears it or a seek clears it (including a pending A, Q3);
  - "Choose an end after the loop start" for R4.

  When a seek clears the loop, the notice is queued until after the seek's own card, so "Loop cleared" is the card the person sees. Opening another file clears the loop silently. Resolves the deferred question on notice wording.
- KTD11. **Hover card and mini player.** Inside an active passage, the timeline hover card prefixes "Loop · " to the time, ahead of any intro/outro name. The mini player's notice text shows "Loop 1:00", "Looping", "Loop cleared" and "End after start". These fit its short time slot. Resolves the remaining deferred questions.
- KTD12. **Menu and context-menu labels follow the cycle.** The menu bar's Playback menu gets "Mark Loop Start", "Mark Loop End" or "Clear Loop" (shortcut `L`), retitled on `aboutToShow` like Play/Pause and gated on the same `canControl` plus not clip editing. The right-click menu gets the sentence-case "Mark loop start", "Mark loop end" or "Clear loop", bound to `abLoop.stage`. Governs R5.

### High-Level Technical Design

The loop's states and the events that move between them:

```mermaid
stateDiagram-v2
  [*] --> Off
  Off --> Pending: L marks A (R1)
  Pending --> Pending: L at or before A, notice (R4)
  Pending --> Looping: L marks B, mpv ab-loop set (R2)
  Pending --> Off: seek before A (R8)
  Looping --> Off: L (R3)
  Looping --> Off: seek outside A..B (R8)
  Looping --> Looping: handle drag, seek inside A..B (R7, R8)
  Pending --> Off: new file, History, clip editor opens (R9, KTD8)
  Looping --> Off: new file, History, clip editor opens (R9, KTD8)
```

### Assumptions

- mpv 0.38 and later loop at B when it is at or past the end of the file, because they treat reaching B like reaching the end and run their file-loop step there. This comes from recalling mpv's `handle_loop_file`. The AE6 smoke check tests it on every platform, and KTD7 says what to add where it is wrong.
- mpv's loop seek arrives in Player as an ordinary `time-pos` change. `observePosition` does not treat it as a user seek, so it never reaches KTD4's check.
- The 12 s smoke fixture at 24 fps is long enough for loops of 1–2 s, so each check waits only a few seconds of real playback.

### Sequencing

U1 → U2 → U3 → U4 → U5 → U6 → U7. The rules and the engine come first, because every visible part reads `abLoop`. The timeline (U5) needs U2's `adjust` and `finishAdjust`.

---

## Implementation Units

### U1. Loop rules and the `ABLoop` object

**Goal:** the loop's state and rules exist and are tested without mpv.

**Requirements:** R1–R4, R7, R8; KTD3, KTD5.

**Dependencies:** none.

**Files:**
- `src/desktop/ABLoop.h`, `src/desktop/ABLoop.cpp` (new)
- `src/desktop/ABLoopTests.cpp` (new), with an `ab-loop` test in `src/desktop/CMakeLists.txt` and the new sources added to `player-qt`
- `src/desktop/Playback.h` (member and `friend class ABLoop`)
- `src/desktop/main.cpp` (`abLoop` context property)

**Approach:**
1. Put the value type with the rules of KTD5 and KTD6's clamp in `ABLoop.h`, depending only on Qt Core.
2. Make `ABLoop` a `QObject` member of `Playback` that holds `start`, `end` and `stage` (off, pending, looping) and notifies QML on change.
3. In this unit, `cycle()` only changes state and emits notices. U2 connects it to mpv.

**Patterns to follow:** `Navigation` as a `Playback` member exposed as `nav`; `ClipFormat` with `clip-format-tests` for a Qt Core-only test target.

**Test scenarios (CTest, `ab-loop`):**
- From off, a cycle at 60 marks A at 60 and moves to pending.
- From pending at A=60, a cycle at 68 moves to looping with 60–68.
- Covers AE3. From pending at A=60, a cycle at 60 or at 55 stays pending with A=60 and reports the R4 notice.
- From looping, a cycle moves to off and empties both ends.
- Covers AE5. With 60–68 looping, targets 73 and 57 clear, while 60, 64 and 68.03 keep.
- Covers AE2. With only A=60, target 70 keeps and target 50 clears.
- Covers AE4. Dragging B of 60–68 to 72 gives 60–72, dragging A to 75 clamps A to 71.9, and dragging B past the duration clamps it to the duration.

**Verification:** the `ab-loop` test passes in CTest.

### U2. The loop drives mpv and the seek rule

**Goal:** `L` actually repeats the passage, outside seeks clear it, and file changes reset it.

**Requirements:** R1–R4, R8, R9, R12; KTD1, KTD2, KTD4, KTD6, KTD10.

**Dependencies:** U1.

**Files:**
- `src/desktop/ABLoop.cpp`
- `src/desktop/Playback.cpp`
- `src/desktop/ABLoopChecks.inc` (new), included from `src/desktop/Smoke.cpp` after the seek checks, where the 12 s `Episode 2.mkv` fixture is loaded

**Approach:**
1. On entering looping, set `ab-loop-a` and `ab-loop-b` on `handle()` and remember that handle. On leaving it, reset both to `no` on the remembered handle.
2. Clear on `mediaChanging`, which `resetMedia` emits for open, episode steps and History.
3. Call the KTD5 rule from `seekTo` with the exceptions in KTD4. A clear on seek queues the "Loop cleared" notice (KTD10).
4. Implement `adjust` and `finishAdjust` per KTD6. The return seek to A goes through `seekTo` as one of the loop's own seeks.
5. Leave `save()` and the checkpoint timer as they are (R12).

**Patterns to follow:** `Playback::setPaused` and `selectTrack` for mpv property writes with error checks; `ClipExport::markEnd` for the R4 notice.

**Test scenarios (smoke):**
- Covers AE1. Playing from 1 s, `L` at about 1 s then `L` at about 2.5 s makes mpv's `time-pos` return near A at least twice, with `ab-loop-a` and `ab-loop-b` set. A third `L` resets both properties to `no`, and playback passes 3 s.
- `L` once shows "Loop start · 0:01" and leaves `ab-loop-a` at `no` (KTD2).
- Covers AE3. Paused at A, `L` keeps the loop pending and shows "Choose an end after the loop start".
- Covers AE5. With a 1–3 s loop, Right lands at about 12 s or the end, clears the loop and shows "Loop cleared". A fresh loop and Left also clear it.
- A seek inside the passage (a timeline click at 2 s) keeps the loop.
- Covers AE2. With only A at 2 s, Shift+Right keeps A and `L` then loops 2–7 s. With only A at 6 s, Shift+Left clears A.
- A timeline drag that passes outside the passage and is released inside it keeps the loop.
- A bookmark jump and Jump to time outside the passage each clear it.
- Covers AE7. With a loop active, N opens `Episode 10.mkv` with stage off and both mpv properties at `no`. Returning to History does the same.
- Progress saved while looping records a position inside the passage.

**Verification:** all scenarios pass in smoke, and the existing seek checks still pass.

### U3. Auto-skip, end of file, crossfade and the clip editor

**Goal:** the loop keeps repeating near the end of a file and never fights the modes that move playback on their own.

**Requirements:** R10, R11, R13; KTD7, KTD8.

**Dependencies:** U2.

**Files:**
- `src/desktop/Segments.cpp`
- `src/desktop/Playback.cpp` (`finishPlayback`, `updateBlend`)
- `src/desktop/ClipExport.cpp` (`toggle`)
- `src/desktop/ABLoopChecks.inc`, `src/desktop/CrossfadeChecks.inc`

**Approach:**
1. Add the loop's stage (not off) to the existing `clipEditing` guards in `Segments::update` and `Playback::updateBlend` (KTD8).
2. If the AE6 check fails on a platform, add KTD7's branch in `finishPlayback`, after the end-of-file test and before anything completes.
3. Clear the loop when `ClipExport::toggle` opens the editor.

**Patterns to follow:** the `clipEditing` checks in `Segments.cpp` and `Playback.cpp`.

**Test scenarios (smoke):**
- Covers AE6. On the fixture with an outro chapter and auto-skip on, a loop from inside the outro to the last frame repeats at least twice. The outro is not skipped, `eof-reached` never stays true, `nextFile` stays empty and the next-file prompt stays hidden.
- With the completion policy set to Always, a loop ending on the last frame keeps repeating and no other file opens.
- With crossfade on and an audio track looping its last 3 s, no second deck starts, and the track repeats at full volume.
- With auto-skip on, A marked just before the outro chapter, playing into the outro and pressing `L` starts the loop with no outro skip.
- With crossfade on, A marked in a track's last 12 s survives until `L` marks B.
- On `Audio only.m4a`, `L`, `L` loops the passage (R13).
- Opening the clip editor with a loop active clears it, and `L` while the editor is open changes nothing.

**Verification:** all scenarios pass in smoke. The existing clip, crossfade and intro/outro checks still pass.

### U4. `L`, the menu bar and the right-click menu

**Goal:** people can drive the loop from the keyboard and from both menus.

**Requirements:** R1–R3, R5, R13; KTD10, KTD12.

**Dependencies:** U2.

**Files:**
- `src/desktop/Player.qml` (`Shortcut` for `L`; right-click `Command`)
- `src/desktop/DesktopMenus.cpp` (Playback menu entry)
- `src/desktop/Glyph.qml` (`loop` symbol)
- `src/desktop/ABLoopChecks.inc`

**Approach:**
1. Add `Shortcut { sequence: "L" }` enabled on `root.canControl && !clips.editing`, with no auto-repeat, so a held key does not mark and clear at once.
2. Add a right-click `Command` after "Time, chapters and bookmarks…", labelled from `abLoop.stage` (KTD12).
3. Add a Playback menu action after "Add Bookmark", retitled on `aboutToShow`.
4. Draw the `loop` glyph as two arrows in a loop, matching the 24 px line style of the existing glyphs.

**Patterns to follow:** the `B` bookmark shortcut and its menu entry; Play/Pause retitling in `DesktopMenus.cpp`; `Command` items in `Player.qml`.

**Test scenarios (smoke):**
- Pressing `L` three times through `keyPress` moves the stage from off to pending, then looping, then off, with the KTD10 card text each time.
- The right-click menu's loop command reads "Mark loop start", then "Mark loop end", then "Clear loop", and triggering it advances the cycle.
- In picture in picture and in fullscreen, `L` marks and loops (R13).
- With a modal open (Settings) or the episode search focused, `L` does nothing.

**Verification:** scenarios pass in smoke. The menu bar entry's title and enabling are checked in the Xvfb run in the Verification Contract, since smoke does not build `DesktopMenus`.

### U5. Passage, marker and handles on the timeline

**Goal:** people see the passage and drag its ends.

**Requirements:** R6, R7; KTD6, KTD9, KTD11.

**Dependencies:** U2.

**Files:**
- `src/desktop/Timeline.qml`
- `src/desktop/ABLoopChecks.inc`

**Approach:**
1. Inside the slider, after the background and before the bookmark `Repeater`, add the band, the A marker and two handle items with the `objectName`s `loopBand`, `loopStartHandle` and `loopEndHandle`. Use the same x mapping as bookmarks (`track.x + track.width * time / slider.to`).
2. Hide all of it in `strip.preview` and when the stage is off.
3. Each handle records the end's value and the pointer's x at press. Its drag calls `abLoop.adjust(end, pressValue + 0.1 * dx)`, never the pointer's absolute time, and its release or cancellation calls `abLoop.finishAdjust()`. Accept the press so the slider never starts a scrub.
3a. While a handle is dragged, show the end's time in a label above the handle (the hover card style), so the person sees the new time without reading the track.
4. Make `strip.dragging` true while a handle is pressed as well as while the slider is, so the floating controls in fullscreen and picture in picture do not hide mid-drag.
5. Extend the hover card's `previewTime` text with KTD11's prefix.

**Patterns to follow:** the bookmark markers and the hover card in `Timeline.qml`; the clip editor's trim handles in `ClipDrawer.qml` for drag handling.

**Test scenarios (smoke):**
- With only A marked, the A marker is visible at A's x, the band and the B handle are hidden, and a press on the marker scrubs.
- With a 1–3 s loop, the band spans from A's x to B's x.
- Covers AE4. Dragging `loopEndHandle` 20 px right from B=3 s sets B near 5 s (0.1 s per pixel, independent of the track's width) while the loop keeps running, mpv's `ab-loop-b` follows, and the drag label shows B's time. Dragging `loopStartHandle` far right stops 0.1 s before B.
- Dragging B to before the playhead and releasing seeks to A, and the loop stays active.
- A press on a handle never sets `player.paused` through `beginScrub`.
- Pressing the track away from the handles, including on a bookmark marker, still scrubs to that point.
- On a loop narrower than 12 px, a press just left of the band drags A and a press just right of it drags B.
- In fullscreen, holding a handle still for 4 s keeps the controls visible.
- Hovering inside the passage shows "Loop · 0:02" in `previewTime`.
- Covers AE7. After N, no loop item is visible.

**Verification:** scenarios pass in smoke. A capture from the Xvfb run shows the band, the handles, a bookmark and an intro cutout reading clearly together, in both light and dark appearance.

### U6. Mini player notices

**Goal:** the mini player tells the person what `L` did.

**Requirements:** R13; KTD11.

**Dependencies:** U4.

**Files:**
- `src/desktop/MiniPlayerControls.qml`
- `src/desktop/MiniPlayerChecks.inc`

**Approach:** handle the `loop` symbol in `onIndicatorRequested` by showing a short-text property that `ABLoop` sets with each notice (KTD11). Do not parse the card text.

**Patterns to follow:** the existing `speed`, `muted` and `volume` branches.

**Test scenarios (smoke):**
- In the mini player with a track playing, `L` shows "Loop 0:03" in place of the time, `L` again shows "Looping", and the passage repeats.
- A third `L` shows "Loop cleared". The feedback card stays hidden throughout, as the existing mini player check requires.

**Verification:** scenarios pass in smoke.

### U7. Shortcut sheet and guides

**Goal:** people can find `L` and the handles.

**Requirements:** R14.

**Dependencies:** U4, U5.

**Files:**
- `src/desktop/Shortcuts.qml`
- `docs/guide.md`
- `src/desktop/README.md`

**Approach:**
1. In the sheet's playback section, after "Skip intro or outro", add "Loop a passage (start, end, clear)" with key `L`.
2. Add "Adjust loop start or end" with "Drag on timeline" in the same section.
3. Add a row to the macOS keyboard table, a clause to the Linux keyboard paragraph, and a row to the README shortcut table.
4. Add one short guide paragraph on what clears the loop (R8, R9).

**Test expectation:** none -- documentation only.

**Verification:** the sheet, both guide sections and the README name `L` and the drag behavior.

---

## Verification Contract

| Gate | Command or check | Applies to |
|---|---|---|
| Linux build and unit tests | In the `player-qt-ci:26.04` container, with the worktree mounted read-only at `/src` and this worktree's own `player-qt-build-ab-loop` volume at `/build`: `cmake -S /src -B /build`, then `cmake --build /build`, then `ctest --test-dir /build`. No apt in the container. | all units |
| Linux smoke | From `/src/src/desktop`: `xvfb-run -a bash smoke.sh /build/src/desktop/player`. The binary is `player`, not `player-qt`. Expect every new loop check's PASS line and no FAIL. | U2–U6 |
| Linux UI check | In the same container under Xvfb, start the real app (not smoke mode) on a test video and drive it with the XTEST script (`player-wt/shots/xtest.py`). Open the menu bar's Playback menu before and after `L`, drag both handles, and capture each state with `ffmpeg -f x11grab`. Write the captures under `$HOME`, not `/tmp`. | U4 menu bar, U5 drawing |
| Windows x64 | `~/.local/share/player-windows/ci.sh qualify` from the worktree. Touch the sources first, since the VM builds incrementally. Run it only while no container build or smoke run is going. | all units |
| macOS and Windows ARM | CI on the pull request. They prove KTD1's return to A on Homebrew's and MSYS2's mpv. | all units |
| Manual, real desktop | Owner: loop a line in a video and a passage in a song, drag both ends, seek out, press N, and try the mini player. | R1–R13 |

---

## Definition of Done

- Every requirement R1–R13 has a passing CTest or smoke check, or for R5's menu bar entry and R6's appearance, the Xvfb captures above. R14 is checked by reading the shortcut sheet, both guide sections and the README for `L` and the drag behavior.
- Linux CTest and smoke pass in the container, Windows x64 passes in the VM, and CI passes on every platform of the pull request.
- No path leaves `ab-loop-a` or `ab-loop-b` set on any mpv handle after the loop clears, a file changes, or History opens. A smoke check reads both properties on every deck.
- If KTD7's fallback was added, the PR description names the platform whose AE6 check needed it.
- No experimental or abandoned code, debugging output or unused helpers remain in the diff.
- The pull request closes #194 and lists Q1–Q4 with the defaults taken.
