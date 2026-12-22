---
title: Sleep Timer - Plan
type: feat
date: 2026-12-22
topic: sleep-timer
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Sleep Timer - Plan

> **Updated behavior.** The decision to stay paused in the file (KD3) was superseded after review. When a timer expires, Player saves progress and returns to History, including when playback is already paused. The original plan below records the earlier behavior.

## Goal Capsule

- **Objective:** Someone who falls asleep to a series or music in Player wakes up with playback stopped where they chose, their resume point exact, and no episodes wrongly marked as watched.
- **Means:** a session-only timer model owned by `Playback` that overrides the completion policy while it counts files, fades the sound with an mpv filter, then pauses and saves (KTD1, KTD2, KTD4).
- **Product authority:** issue #186 (`406labs/player`) and the decisions below.
- **Execution profile:** one pull request from `feat/sleep-timer` (branched from `origin/main` at `db833b3`, fast-forwarded to `2f91fc6` after PR #206 merged) to `main`, closing #186. Recheck open pull requests for #186 before implementing and again before opening the pull request, since Carlos works on the same issue list. On 2026-12-22 no open pull request mentions #186. Open PR #206 (Carlos, `show-update-checks`) edits `src/desktop/Player.qml` and `src/desktop/Smoke.cpp`; if it merges first, rebase and rerun smoke. The local worktree `feat/ab-loop` (#194) will also edit `src/desktop/Player.qml`, `src/desktop/Playback.cpp` and `docs/guide.md`, and likely `DesktopMenus.cpp` and `Smoke.cpp`; expect a rebase conflict with whichever lands second, mostly in the right-click menu, the overlay pills and the Playback menu.
- **Stop conditions:**
  - Stop and ask if the warning's two actions cannot fit the 360 × 112 mini player without covering the title or the transport buttons.
  - Stop and ask if removing the fade filter after the pause makes an audible jump on resume, or if any step of the timer writes the volume, the completion policy or another setting.
- **Finishes and ships:** the implementing agent tests on Linux (container, CTest, smoke and an Xvfb + XTEST check of the menu bar and the warning) and on Windows x64 (VM), opens the pull request and watches CI. It never merges. The owner checks the timer on a real desktop with a shortened minute (KTD10).
- **Open blockers:** none. Q1 is answered (KD6).

---

## Product Contract

Product Contract preservation: requirements, decisions and examples unchanged; Sources gained the planning research and Scope Boundaries two considered-and-not-built items. The three "Deferred to Planning" questions are answered by KTD5, KTD7 and KTD8 and removed from Outstanding Questions; Q1 was new and is now answered by KD6, which also changed R10, added AE8, and changed KTD2, KTD7, KTD8, U1 and U5. R13's guide update also covers `src/desktop/README.md`, which describes the same Qt app.

### Summary

A **Sleep timer** submenu sets when playback stops: after 15, 30, 45, 60 or 90 minutes, after this episode, after 2 or 3 episodes, or at the end of the folder. When it fires, the volume fades out, Player pauses on the exact spot and saves progress. A minute before, a notice offers to add 15 minutes (or, for episode and folder timers, one more episode) or cancel the timer.

### Problem Frame

Many people fall asleep to a series or music. With **Always load next**, Player keeps opening the next file all night and marks each one as watched, so in the morning the resume point and the watched state are both wrong, which breaks the feature Player is built around. Other players (VLC, mpv scripts) offer a sleep timer, so people expect one.

### Key Decisions

- KD1. **Minutes, episode counts and end of folder are all offered.** "After this episode" is the one-episode case of the count, so the options form one list. Governs R1, R5, R6. (session-settled: user-directed — the user asked for all three rather than choosing between keeping "end of folder", replacing it with "after N episodes", or dropping it.)
- KD2. **Episode and folder options keep loading the next file without asking.** With the default **Ask every time** policy, playback already stops after each file, so these options only help if they carry on to the limit. Governs R6.
- KD3. **When the timer fires, Player stays paused in the file.** Space resumes from the same spot. Governs R8. (session-settled: user-directed — chosen over returning to History and over quitting Player.)
- KD4. **A notice a minute before lets the person add 15 minutes or cancel.** Someone still awake can keep going without opening a menu, and nothing is postponed by accident. Governs R10. (session-settled: user-directed — chosen over extending on any mouse or key activity and over no warning; the user added the cancel action.)
- KD5. **The timer lasts only for this session.** It is not remembered across launches or offered as a default. Governs R12.
- KD6. **On an episode or folder warning the extend action is +1 episode, not +15 min.** Clicking it lets the final file finish, loads the next file without asking, and stops at the end of that file. When there is no next file the action is hidden, so the warning offers only **Cancel timer**; this is always the case for "At end of folder", whose final file is the last one. Minute timers keep **+15 min**. Governs R10. (session-settled: user-directed — chosen over "+15 min after the final file's end" and over offering only **Cancel timer**.)

### Requirements

**Setting the timer**

- R1. A **Sleep timer** submenu in the menu bar's Playback menu and in the right-click menu offers: Off, 15 min, 30 min, 45 min, 60 min, 90 min, After this episode, After 2 episodes, After 3 episodes, and At end of folder.
- R2. The active option is checked and shows what is left (minutes, or episodes including the current one). Choosing another option replaces it; choosing Off cancels it.
- R3. Setting, changing or cancelling the timer shows a brief notice with the choice.
- R4. The timer works for video and audio-only files, in fullscreen, picture in picture and the mini player.

**When it counts**

- R5. Minute options count real time from when they are set, whether playback is playing or paused, and across files the person opens.
- R6. Episode and folder options count files that play to their natural end, starting with the current one. Until the limit, each finished file loads the next one without the "Load the next file?" prompt, whatever **When a file finishes** says. A file skipped with N/P or opened by hand does not count as finished.
- R7. "At end of folder" stops after the last file Player would autoplay in that folder; if there is no next file, it behaves like "After this episode".

**Stopping**

- R8. When the timer fires during playback, the volume fades to silence over a few seconds, then Player pauses on that spot, saves progress, and returns the volume to its previous level for the next play. The person's volume setting never changes.
- R9. For episode and folder options, the fade ends with the final file, which is marked watched as it finished; the next file is not loaded and the next-file prompt does not appear. Audio crossfade into a next track does not happen at that point.
- R10. One minute before a minute timer fires, a notice says playback will stop in 1 minute, with **+15 min** and **Cancel timer** actions. For episode and folder options the notice appears one minute before the final file ends, with **+1 episode** and **Cancel timer**; **+1 episode** makes the next file the final one and loads it without asking, and is hidden when there is no next file. Ignoring the notice lets the timer fire.
- R11. If playback is already paused when a minute timer fires, the timer simply ends with no fade and a brief notice.
- R12. Returning to History, quitting Player, or choosing Off cancels the timer. It is never restored on the next launch.

**Discoverability**

- R13. `docs/guide.md` describes the sleep timer, its options, the warning notice, and how it overrides **When a file finishes** while set.

### Acceptance Examples

- AE1. **Covers R5, R8.** Given an episode playing at 10:00 and a 30 min timer set, when 30 minutes pass, then the sound fades out, playback pauses at about 40:00, and the History card for the folder resumes at that point. The next launch plays at the earlier volume.
- AE2. **Covers R6, R9.** Given **Ask every time** and "After 2 episodes" set during episode 3, when episode 3 ends, then episode 4 loads and plays without the prompt; when episode 4 ends, it fades out, both are marked watched, and episode 5 is not loaded.
- AE3. **Covers R6.** Given "After 2 episodes" set during episode 3, when the person presses N to jump to episode 4, then episode 4 is still the first finished file to count, and the timer shows 2 left.
- AE4. **Covers R10.** Given a 15 min timer with 1 minute left, when the person clicks **+15 min**, then the timer shows 16 minutes left and playback continues; clicking **Cancel timer** instead turns it off.
- AE5. **Covers R11.** Given a 30 min timer and the person paused by hand 10 minutes ago, when the timer fires, then nothing plays or fades and a notice says the sleep timer ended.
- AE6. **Covers R7.** Given "At end of folder" while playing the last episode, when it ends, then playback fades out and stops there.
- AE7. **Covers R12.** Given an active timer, when the person returns to History, then the timer is cancelled and opening another file does not bring it back.
- AE8. **Covers R10.** Given "After this episode" on episode 3 with 1 minute left, when the person clicks **+1 episode**, then episode 3 ends without a fade, episode 4 loads without the prompt, and playback fades and stops at the end of episode 4. Given "At end of folder" on the last episode, the warning shows only **Cancel timer**.

### Scope Boundaries

- Shutting down or suspending the computer, or quitting Player when the timer fires.
- Remembering the last timer or setting a default timer.
- Custom durations beyond the listed presets, and a keyboard shortcut for the timer.
- Showing a countdown permanently on the controls; the remaining time lives in the menu and the notices.
- Considered and not built: rewinding the resume point by the fade length so the faded seconds are not missed. Nothing asked for it and the fade is 5 s; revisit if people report losing the last line before sleep.
- Considered and not built: counting time the computer spends suspended toward a minute timer. Playback is stopped while suspended, so nothing plays on; revisit only if a timer is reported firing late after a resume.

### Dependencies / Assumptions

- Pausing already lets the display sleep (`docs/guide.md:68`), so stopping with a pause needs no extra handling for screen sleep.
- Automatic pauses do not run the save that a manual pause runs (`src/desktop/Playback.cpp:584`), so the timer's pause must save progress itself.

### Outstanding Questions

None open.

- Q1 (resolved 2026-12-22, KD6). What does the extend action do on the warning of an episode or folder timer? Answer: it is **+1 episode**; the next file loads without asking and becomes the final one, and the action is hidden when there is no next file. The provisional "+15 min after the final file's end" and the "Cancel timer only" alternative were rejected.

### Sources / Research

- `src/desktop/Playback.cpp:852-866`: `finishPlayback()` applies the completion policy; `:481-515` `scanFolder()` picks the next autoplay file and opens it for **Always load next**.
- `src/desktop/Playback.cpp:985-1044`: `updateBlend()` and `startBlend()`; a crossfaded track counts as finished in `startBlend()` without passing through `finishPlayback()`.
- `src/desktop/Player.qml:579-660`: the "Load the next file?" prompt.
- `src/desktop/PlaybackStore.cpp:197-201`: a file counts as watched within 5 s of its end.
- `src/desktop/Playback.cpp:83-92`, `:594-599`, `:708-709`, `src/desktop/main.cpp:674`: progress saves (15 s checkpoint, manual pause, file change, quit).
- `docs/plans/2026-12-16-1234-feat-audio-crossfade-plan.md` (KTD2), `src/desktop/Crossfade.h` and `Playback::fadeLast`: fades made with mpv `afade` filters placed by the track's own time, last in the chain.
- `src/desktop/DesktopMenus.cpp:131-152` and `src/desktop/Player.qml:354+`: Playback menu and right-click menu, which already have submenus with checkable items and a title that shows a value (`Playback Speed · 1.000×`).
- `src/desktop/Player.qml:688-752`: the Skip Intro button and the "Fix Subtitles"/"Undo Fix" pill with a dismiss button.
- `src/desktop/MiniPlayerControls.qml`: the mini player shows short notices in place of the time; the feedback card is suppressed there.
- `src/desktop/Smoke.cpp:1695`: smoke reaches a named `QTimer` (`progressCheckpoint`) to check timing; `src/desktop/CrossfadeChecks.inc` reads mpv's `af` property to check fades.
- `docs/guide.md:1-3`: the guide covers the SwiftUI and GTK apps and points to `src/desktop/README.md` for Player 1.0; recent Qt features update both.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **A separate `SleepTimer` model that knows nothing about mpv, owned by `Playback`.** It holds the chosen option, the deadline or the files left, the warning state and the labels, and exposes them to QML as the `sleepTimer` context property. `Playback` owns it as a member, as it owns `navigation`, and wires its signals in the constructor, so smoke reaches it through the `Playback` it already holds. Keeping mpv out lets the counting rules be unit-tested in CTest with a fake clock.
- KTD2. **While an episode or folder timer has files left, the effective completion policy is "always".** `completionPolicy()` returns "always" when the timer is counting files and the current file is not the final one. Every caller of the policy then follows it: `finishPlayback()`, the folder scan that opens the next file, and the crossfade gate in `updateBlend()`, which today reads `audioCompletion` directly and switches to `completionPolicy()`. The saved setting is never written. **+1 episode** (KD6) adds one file to the count, so the current file stops being final, its fade is removed, and the override holds for it. Governs R6; instantiates KD2.
- KTD3. **A natural finish is counted in two places: `finishPlayback()` and `startBlend()`.** Both mean the file played to its end; `startBlend()` is how a crossfaded track ends. Opening a file through `open()` or N/P never counts. Governs R6.
- KTD4. **"Final file" is decided before the file ends.** The current file is final when an episode timer has 1 left, or when an episode or folder timer has no next autoplay file. The autoplay choice in `scanFolder()` moves into a helper that runs when the folder scan finishes and again on `mediaReady`, since the scan can finish before the file reports whether it has video. Until the scan has finished, the file is not final. On a final file: no crossfade is prepared, the fade is placed at its end (KTD5a), and `finishPlayback()` saves and stops without scanning for the next file. Governs R7, R9.
- KTD5. **The fade is an mpv `afade` filter labelled `@sleepfade`, placed last with `fadeLast` and removed after the pause.** It never touches `volume`, so the setting and its saved value are unchanged, and removing the filter restores the sound for the next play. Length: 5 s, or half the file when shorter. Shape: `qsin`, like the crossfade's equal-power fades. A new `Crossfade::sleepOut(start, length)` builds the filter text next to `fadeIn`/`fadeOut`. Governs R8, R9.
  - KTD5a. For a minute timer, the fade starts at the current track time on every audible deck, so a crossfade in progress also fades. For a final file, it starts at `duration − length` and is placed again after a seek, as `updateBlend()` re-cues the crossfade.
  - KTD5b. The pause follows when the track time reaches the fade's end, with a real-time fallback of `length / speed + 2 s`. If the file ends during the fade, `finishPlayback()` treats it as a final file. A manual pause during the fade ends the timer as R11 describes. An equalizer or volume change during the fade re-places the filter last, as `protectBlend(true)` does for the crossfade.
- KTD6. **The timer's stop is one `Playback` step: pause every audible deck, read `time-pos`, save, remove the filter, end the timer, show the notice.** It reuses `setPaused`, `observePosition` and `save()`, the same calls `togglePause()` makes, and emits `indicatorRequested("sleep", …)`. Governs R8, R11; instantiates KD3.
- KTD7. **The warning is a pill over the video, like "Fix Subtitles"/"Undo Fix", with a label pill and two action pills.** The `Pill` component moves out of `Player.qml` into `OverlayPill.qml` and the subtitle fix uses it unchanged. The warning sits bottom right above the controls, stacked above Skip Intro and Fix Subtitles when they show. It reads "Stopping in 1 min" (or "Stopping after this episode"), then **+15 min** (or **+1 episode** for a file timer, hidden when there is no next file, KD6) and **Cancel timer**. The pills take focus only from Tab, so a click leaves the keys with the player. When the three pills do not fit the window width minus its margins, as in picture in picture at its 240 px minimum, the label pill takes its own row above the two action pills. It hides while a modal, the tools popup or the next-file prompt is open and comes back when they close. In the mini player, `MiniPlayerControls.qml` shows a compact form: the countdown in place of the time, with an icon-only extend button (+15 or +1, hidden like the pill) and a close button. Governs R4, R10; instantiates KD4.
- KTD8. **Menu labels show what is left on the checked item and on the submenu title.** The checked item reads "30 min · 12 min left", "After 2 episodes · 1 left" or "At end of folder · 4 left"; the title reads "Sleep Timer · 12 min left". The menu bar sets these in `aboutToShow`, as the speed submenu does, so they are a snapshot on macOS, Windows and Linux alike. The right-click menu binds to the model and updates while open. Under one minute the label reads "< 1 min left". A file timer extended with **+1 episode** keeps its original item checked and shows the files left, for example "After this episode · 2 left". Governs R2.
- KTD9. **Notices go through `Playback::indicatorRequested` with a new `sleep` glyph.** The feedback card shows them in the window, fullscreen and picture in picture. `MiniPlayerControls.qml` shows a short form in place of the time, as it does for volume. A moon glyph is added to `Glyph.qml`. Governs R3, R4, R11.
- KTD10. **One minute length drives every duration, and tests shorten it.** The model's minute is 60 000 ms. Smoke sets it directly on the model. `PLAYER_QT_SLEEP_MINUTE_MS`, read once at startup, shortens it in a real run, for the Xvfb + XTEST checks of the menu bar (smoke skips `DesktopMenus`) and for the owner's manual check. The minute timer's warning and the episode warning use the same minute. The fade length does not scale.
- KTD11. **Returning to History cancels the timer in `Playback::showHistory()`.** Every path to History goes through it, including the "Return to history" policy at the end of a file during a minute timer and a playback error. Opening another file does not cancel a timer (R5, R6). Quitting needs nothing, since the model is never saved. Governs R12; instantiates KD5.
- KTD12. **The episode and folder warning uses the time left in the final file at the current speed.** It shows when `(duration − position) / speed` is one model minute (KTD10) or less, so a final file shorter than a minute shows it from its start. A minute timer's warning shows only while playing; if the person resumes in the last minute, it appears then. Governs R10.
- KTD13. **Once the timer stops, nothing already under way starts playback again.** Three things can outlive the stop, and each is cleared on every stop path, including a deadline that passes while playback is already paused (R11): a folder scan opens the next file only when the end of the file asked for it (`advanceAfterScan`, set in `finishPlayback()`), so a late scan opens nothing; a file that autoplay is still loading when the deadline passes stays paused once loaded (`holdLoad`); and letting go of a timeline scrub or a timing drag keeps the pause (`resumeAfterScrub`, `resumeAfterHold`). A manual pause before the deadline still only ends the timer. Governs R8, R11.

### High-Level Technical Design

The timer's states:

```mermaid
stateDiagram-v2
  [*] --> Off
  Off --> Minutes: choose 15–90 min
  Off --> Files: choose episodes or folder
  Minutes --> MinuteWarning: 1 min left and playing
  MinuteWarning --> Minutes: +15 min
  Files --> FinalFile: final file starts (KTD4)
  FinalFile --> FileWarning: 1 min left in the file (KTD12)
  FileWarning --> FinalFile: seek back
  FileWarning --> Files: +1 episode, when a next file exists (KD6)
  Minutes --> Fading: deadline while playing
  MinuteWarning --> Fading: deadline while playing
  FileWarning --> Fading: fade start reached
  Minutes --> Off: deadline while paused (R11)
  MinuteWarning --> Off: deadline while paused (R11)
  Fading --> Off: fade end, or file end, or manual pause (KTD5b, KTD6)
  Minutes --> Off: Off, Cancel timer, History
  MinuteWarning --> Off: Cancel timer
  Files --> Off: Off, History
  FinalFile --> Off: Off, History
  FileWarning --> Off: Cancel timer
```

What happens when a file reaches its end, as directional guidance:

```mermaid
flowchart TB
  A[File reaches its natural end: eof or a crossfade starts] --> B{Episode or folder timer active?}
  B -- no --> P[Normal completion policy]
  B -- yes --> C[Count one finished file]
  C --> D{Was this the final file, or was the timer fading?}
  D -- yes --> S[Pause at the end, save, remove the fade, end the timer, show the notice. No next file, no prompt]
  D -- no --> N[Policy is 'always' for this file: open the next one, with crossfade if it is on]
```

### Assumptions

- A minute timer's warning while paused adds nothing, so it shows only while playing (KTD12). The product contract does not say either way.
- "At end of folder" shows the files left in the folder, counting the current one, on its checked item (KTD8). R2 names minutes and episodes; the folder count comes from the same autoplay list as R7.
- When a timer counts files and crossfade is on for audio, the counted tracks blend into each other as they would with **Always load next**, because R6 makes the timer behave like that policy. The final track never blends (R9).
- mpv's `afade` uses the track's own time after a seek, as the crossfade relies on (`Crossfade.h`). U3 checks it for the final-file fade.

### Sequencing

U1 → U2 → U3 → U4 → U5 → U6. The model comes first so the rules are tested alone. Completion and counting (U2) come before the fade (U3) because the fade's final-file case needs KTD4. The menus (U4) and the warning (U5) are the surfaces over U1–U3.

### Risks

| Risk | Mitigation |
|---|---|
| Removing `@sleepfade` while paused triggers mpv's audio reinit and the equalizer's edit counting (`Playback::filter`). | Use `filter()` so the edit is counted; smoke checks that `af` no longer holds `sleepfade` and the volume is unchanged after resume. Stop condition if resume jumps. |
| A minute timer that fires in the last seconds of a file under **Always load next** would let the next file start at full volume. | KTD5b: a file ending during the fade is final. Smoke covers it with a short file. |
| The final-file decision depends on an asynchronous folder scan and on `hasVideo`. | KTD4 recomputes on scan end and on `mediaReady`, and treats "not yet known" as not final; smoke opens a file near its end to exercise the race. |
| Rebase conflicts with PR #206 and the `feat/ab-loop` worktree in `Player.qml`, `Playback.cpp`, `Smoke.cpp` and the docs. | Keep the sleep warning in its own component file and the smoke checks in `SleepTimerChecks.inc`, so most conflicts stay in a few lines of wiring. |

---

## Implementation Units

### U1. Sleep timer model

**Goal:** a model that holds the timer's option, counts time and files, raises the warning and fire signals, and supplies the labels, with no mpv.

**Requirements:** R1, R2, R5, R6, R10, R12; KTD1, KTD8, KTD10, KTD12.

**Dependencies:** none.

**Files:**
- `src/desktop/SleepTimer.h`, `src/desktop/SleepTimer.cpp` (new), added to `player-qt` in `src/desktop/CMakeLists.txt`
- `src/desktop/SleepTimerTests.cpp` (new), registered as the `sleep-timer` CTest. It catches counting, deadline, extension and label rules with a fake clock. It misses mpv, QML and the menus, which U2–U5 cover in smoke.

**Approach:**
1. The options are a fixed list (Off, 15, 30, 45, 60, 90 min, 1, 2, 3 episodes, end of folder) exposed to QML with their labels.
2. Minute timers keep a deadline on a monotonic clock that tests can replace, and a one-second tick that updates the remaining minutes, the warning and the fire.
3. File timers keep the files left. `Playback` reports a natural finish and whether a next autoplay file exists; the model answers whether the current file is final.
4. Actions: choose an option, extend by 15 minutes, cancel. Each change emits a signal `Playback` turns into a notice (U4).
5. The minute length is a member defaulting to 60 000 ms. `main.cpp` sets it from `PLAYER_QT_SLEEP_MINUTE_MS` when that variable holds a positive number.

**Patterns to follow:** `Crossfade.cpp` and `CrossfadeTests.cpp` for a small model with its own CTest and `CHECK` macro; `Segments.h` for QML properties and notify signals.

**Test scenarios:**
- Choosing 30 min with the clock at 0 reports 30 min left; at 18 min it reports 12 min left and the label reads "30 min · 12 min left".
- At 29 min the warning turns on while playing and stays off while paused; at 30 min the model fires once.
- Covers AE4. A 15 min timer at 14 min, extended, reports 16 min left and the warning turns off; cancelling instead reports Off.
- Choosing 45 min while a 30 min timer runs replaces it and restarts from 45; choosing Off cancels.
- "After 2 episodes": one reported finish leaves 1 and marks the next file final; a second finish ends the timer.
- Covers AE3. "After 2 episodes" with no finish reported, after the current file changes by hand, still reports 2 left.
- "After 3 episodes" with no next autoplay file marks the current file final.
- "At end of folder" with 4 files left reports "· 4 left" and is final when no next file exists.
- "After this episode" extended by one episode with a next file reports "· 2 left", keeps its item checked, no longer marks the file final and turns the warning off; with no next file the extension is refused and the model reports that it cannot extend.
- Under one minute left the label reads "< 1 min left".
- A minute length of 100 ms makes 15 min fire after 1.5 s of fake time.

**Verification:** the `sleep-timer` CTest passes in the container.

### U2. Completion override and file counting

**Goal:** while a file timer runs, finished files load the next one without the prompt, counted finishes advance the timer, and the final file stops with no next file, prompt or crossfade.

**Requirements:** R5, R6, R7, R9, R12; KTD2, KTD3, KTD4, KTD11.

**Dependencies:** U1.

**Files:**
- `src/desktop/Playback.h`, `src/desktop/Playback.cpp`
- `src/desktop/main.cpp` (the `sleepTimer` context property and the environment variable)
- `src/desktop/smoke.sh` (a `Sleep` folder with three short video copies and three short tones, so other checks' fixtures stay untouched)
- `src/desktop/SleepTimerChecks.inc` (new), included from `src/desktop/Smoke.cpp`

**Approach:**
1. Own the model in `Playback` and publish it as `sleepTimer` (KTD1).
2. Make `completionPolicy()` return "always" per KTD2, and switch `updateBlend()`'s policy check to it.
3. Extract the autoplay choice from `scanFolder()` into a helper used at completion and, per KTD4, on scan end and `mediaReady`, so the model knows whether a next file exists.
4. Report natural finishes from `finishPlayback()` and `startBlend()` (KTD3).
5. In `finishPlayback()`, for a final file, save and end the timer without `scanFolder()`; in `updateBlend()`, never prepare a next track for a final file.
6. Cancel the timer in `showHistory()` (KTD11).

**Execution note:** start with the smoke check for AE2 against the `Sleep` folder; it fails today at the prompt.

**Patterns to follow:** `attachTVmaze` and `ordering` for a collaborator `Playback` consults; `CrossfadeChecks.inc` for opening a file near its end with `openAt` and waiting on `player.title`.

**Test scenarios:**
- Covers AE2. With the video policy "ask" and "After 2 episodes" set on `Sleep/1` near its end, `Sleep/2` loads without `nextFile` being set; when `Sleep/2` ends, playback stays paused at its end, `Sleep/3` is not loaded, `nextFile` stays empty, and both files are watched in `PlaybackStore`.
- Covers AE3. With "After 2 episodes" on `Sleep/1`, `stepEpisode(1)` opens `Sleep/2` and the model still reports 2 left.
- Covers AE6. "At end of folder" on `Sleep/3` near its end stops there with no prompt.
- "After 3 episodes" on `Sleep/2` stops after `Sleep/3`, the last file, with no prompt.
- With the policy "history", "After this episode" stays on the file at its end rather than returning to History.
- With audio crossfade at 6 s and the audio policy "ask", "After 2 episodes" on the first tone blends into the second, and the second neither blends nor loads the third.
- Covers AE7. With a 30 min timer, `showHistory()` turns the model Off, and opening a file afterwards shows no timer.
- The setting `videoCompletion` reads "ask" after every scenario above.

**Verification:** the scenarios pass in smoke; the existing crossfade and next-file prompt checks still pass.

### U3. Fade, pause and save

**Goal:** when the timer fires the sound fades to silence, playback pauses where it is, progress is saved and the volume returns for the next play.

**Requirements:** R8, R9, R11; KTD5, KTD5a, KTD5b, KTD6.

**Dependencies:** U2.

**Files:**
- `src/desktop/Crossfade.h`, `src/desktop/Crossfade.cpp` (`sleepOut`)
- `src/desktop/CrossfadeTests.cpp` (the sleep fade reaches silence)
- `src/desktop/Playback.h`, `src/desktop/Playback.cpp`
- `src/desktop/SleepTimerChecks.inc`

**Approach:**
1. Add `Crossfade::sleepOut` with the `@sleepfade` label and the KTD5 shape.
2. On a minute fire: if paused, take the R11 path; otherwise place the fade on every audible deck at its own track time (KTD5a) and stop any crossfade from starting.
3. For a final file, place the fade at its end as it nears and after seeks (KTD5a).
4. End the fade per KTD5b, then run the stop step in KTD6.
5. Re-place the fade last after an equalizer or volume change during it.

**Patterns to follow:** `fadeLast`, `protectBlend` and `filter` in `Playback.cpp`; `togglePause()` for reading `time-pos` and saving on pause.

**Test scenarios:**
- The CrossfadeTests rendering of a sleep fade ends in silence and leaves the samples before its start unchanged.
- Covers AE1. With the minute set to 100 ms and a 15 min timer on a playing file, `af` gains `sleepfade`, then playback pauses, `af` loses `sleepfade`, `volume()` is unchanged, the stored position matches the paused position, and the History entry reports it.
- Covers AE5. With a minute timer firing while paused by hand, no `sleepfade` is added, the model turns Off and the card reads the "Sleep timer ended" notice.
- A minute timer firing 2 s before the end of a file under **Always load next** stops at that file's end and the next file is not opened.
- During a crossfade between two tones, a minute fire puts `sleepfade` on both players and both stop.
- Pressing Space during the fade ends the timer, removes `sleepfade`, and Space again plays at the earlier volume.
- On a final file, seeking back 5 s after the fade starts plays at full level until the fade is reached again.
- Changing the equalizer preset during the fade keeps `sleepfade` last in `af`.
- KTD13. Under **Always load next**: a folder scan that returns after **After this episode** stopped the file opens nothing; a deadline that passes after the file ended, while the scan for the next file is under way, stops there; a deadline that passes while autoplay loads the next file leaves that file paused.
- KTD13. A timeline scrub or a timing drag held through the deadline stays paused when let go.

**Verification:** the scenarios pass in smoke and the `crossfade` CTest passes.

### U4. Menus and notices

**Goal:** the timer can be set from both menus, shows what is left, and every change shows a brief notice in every view.

**Requirements:** R1, R2, R3, R4; KTD8, KTD9.

**Dependencies:** U1.

**Files:**
- `src/desktop/DesktopMenus.cpp`
- `src/desktop/Player.qml` (right-click submenu and its row in the menu's delegate)
- `src/desktop/Glyph.qml` (moon glyph `sleep`)
- `src/desktop/MiniPlayerControls.qml` (short notice)
- `src/desktop/SleepTimerChecks.inc`

**Approach:**
1. In the Playback menu, add a **Sleep Timer** submenu after the speed submenu with one checkable, exclusive action per option; set the checked item, labels and title in `aboutToShow` (KTD8). It is enabled with the rest of the menu (`canControl`).
2. In the right-click menu, add a nested `Menu` with a `Repeater` of checkable `Command`s, and extend the delegate's subMenu mapping with the sleep row and its glyph. Keep the menu inside the window at the smoke sizes.
3. Turn model changes into notices through `indicatorRequested("sleep", …)`: "Sleep timer · 30 min", "Sleep timer · After 2 episodes", "Sleep timer off", "Sleep timer ended".
4. In `MiniPlayerControls.qml`, show a short form of the `sleep` notice in place of the time.

**Patterns to follow:** the speed and aspect submenus in `DesktopMenus.cpp` and `Player.qml`; the volume notice in `MiniPlayerControls.qml`.

**Test scenarios:**
- Right-clicking the picture and opening the sleep row shows the ten options in R1's order, with Off checked.
- Choosing "30 min" from the right-click menu checks it, the card shows "Sleep timer · 30 min", and the item reads "30 min · 30 min left".
- Choosing "Off" shows "Sleep timer off" and checks Off.
- In picture in picture the right-click menu still fits the window with the new row.
- In the mini player, setting a timer shows its short notice in place of the time and the feedback card stays hidden.

**Verification:** the scenarios pass in smoke. The menu bar submenu, its checked item and its labels are checked in the real app under Xvfb with XTEST and a shortened minute, with a screenshot of the open submenu, since smoke does not build `DesktopMenus`.

### U5. Warning with actions

**Goal:** a minute before the timer stops, a notice with **+15 min** (minute timers) or **+1 episode** (file timers, when a next file exists) and **Cancel timer** appears in every view.

**Requirements:** R4, R10; KTD7, KTD12.

**Dependencies:** U3, U4.

**Files:**
- `src/desktop/OverlayPill.qml` (new, moved from `Player.qml`), added to `qt_add_resources` in `src/desktop/CMakeLists.txt`
- `src/desktop/SleepWarning.qml` (new), added to `qt_add_resources`
- `src/desktop/Player.qml`
- `src/desktop/MiniPlayerControls.qml`
- `src/desktop/SleepTimerChecks.inc`

**Approach:**
1. Move `Pill` into `OverlayPill.qml` and point the subtitle fix at it, with no visual change.
2. Build `SleepWarning.qml` from three pills per KTD7, and place it in `Player.qml` with the visibility rules there.
3. In the mini player, add the compact form from KTD7.
4. Wire **+15 min**, **+1 episode** and **Cancel timer** to the model. The extend pill shows **+1 episode** for a file timer and is hidden when there is no next file (KD6); clicking it removes the final file's fade and lets the file finish into the next one.
5. Give each pill an `objectName` for smoke.

**Patterns to follow:** the `subtitleFix` row and `skipSegment` in `Player.qml`; `IconButton.qml` for the mini player buttons.

**Test scenarios:**
- Covers AE4. With the minute at 200 ms and a 15 min timer, the warning appears while playing; clicking **+15 min** shows 16 min left, hides the warning, and playback continues.
- Covers AE4. Clicking **Cancel timer** instead turns the timer Off and hides the warning, and playback continues past the deadline.
- Ignoring the warning lets the fade and pause happen (U3).
- On a final file of an episode timer, the warning reads "Stopping after this episode" from one minute before its end, with **+1 episode** and **Cancel timer**.
- Covers AE8. Clicking **+1 episode** on `Sleep/1` under "After this episode" removes any `sleepfade`, `Sleep/2` loads without `nextFile` being set, and playback stops at the end of `Sleep/2`.
- Covers AE8. "At end of folder" on `Sleep/3` shows the warning without the extend pill.
- After clicking **+15 min**, Space is still accepted and pauses.
- The warning hides while Settings is open and returns when it closes, if still within the minute.
- In fullscreen and picture in picture the warning shows above the controls; with Skip Outro visible it sits above it without overlap.
- At the smallest picture in picture size, all three pills lie fully inside the window.
- In the mini player the countdown replaces the time and both buttons are visible and clickable within 360 × 112.
- The subtitle fix pills look and behave as before.

**Verification:** the scenarios pass in smoke; an Xvfb + XTEST screenshot of the warning in the window and in the mini player is attached to the pull request.

### U6. Guides

**Goal:** the guides describe the sleep timer.

**Requirements:** R13.

**Dependencies:** U5.

**Files:** `docs/guide.md`, `src/desktop/README.md`

**Approach:**
1. In `docs/guide.md`, add a "Sleep timer" subsection to the Linux section with the options, where to find them, the warning and its actions, and the override of **When a file finishes** while a file timer is set.
2. In `src/desktop/README.md`, add the same in a few sentences next to the completion paragraph under "Try it", and mention `PLAYER_QT_SLEEP_MINUTE_MS` under "Verify".

**Test expectation:** none -- documentation only.

**Verification:** both guides name the options, the warning, and the override.

---

## Verification Contract

| Gate | Command or check | Applies to |
|---|---|---|
| Linux build and unit tests | In the `player-qt-ci:26.04` container, no apt, with this worktree mounted read-only at `/src` and its own volume `player-qt-build-sleep-timer` at `/build`: `cmake -S /src -B /build`, `cmake --build /build`, `ctest --test-dir /build`. Expect `sleep-timer` and `crossfade` to pass. | U1, U3 |
| Linux smoke | From `/src/src/desktop`: `xvfb-run -a bash smoke.sh /build/src/desktop/player` (the binary is `player`). Expect the `SleepTimerChecks.inc` PASS lines and no FAIL. | U2–U5 |
| Linux real app | Xvfb + XTEST with `xtest.py` and `ffmpeg -f x11grab` screenshots, `PLAYER_QT_SLEEP_MINUTE_MS=1000`: open the Playback menu bar → Sleep Timer, choose 15 min, reopen to see "· N min left", wait for the warning, click **+15 min**, then let it fire. | U4, U5 |
| Windows x64 | `~/.local/share/player-windows/ci.sh qualify` from this worktree, with no container build or smoke running, after touching the sources if the VM last built another tree. | all units |
| macOS and Windows ARM | CI on the pull request. | all units |
| Manual, owner | A real desktop with `PLAYER_QT_SLEEP_MINUTE_MS` shortened: minute timer fade and resume volume, "After 2 episodes" with **Ask every time**, the warning in the mini player. | R4, R8, R10 |

---

## Definition of Done

- Every requirement R1–R12 has a passing CTest or smoke check, or, for the menu bar labels and the warning's look, an XTEST screenshot. R13 is met when `docs/guide.md` and `src/desktop/README.md` name the options, the warning and the override (U6).
- Linux CTest and smoke pass in the container, Windows x64 passes in the VM, and CI passes on the pull request.
- No setting changes when the timer is set, fires or is cancelled: volume, `videoCompletion` and `audioCompletion` read the same before and after.
- Q1 is answered (KD6) and the warning of a file timer offers **+1 episode** as decided.
- No experimental or abandoned code from approaches that did not pan out remains in the diff.
