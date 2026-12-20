---
title: Playback Keys and Wheel Volume - Plan
type: fix
date: 2026-12-19
topic: playback-keys-and-wheel-volume
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Playback Keys and Wheel Volume - Plan

## Goal Capsule

- **Objective:** Someone watching or listening in Player can pause, seek and change the volume from the keyboard after a file opens whenever no text field, panel or modal is in use, and can change the volume with the mouse wheel over the picture, as in VLC.
- **Means:** keyboard focus returns to the player whenever it drifts outside it while nothing else is in use, and when the picture is clicked; a wheel or touchpad scroll over the picture steps the volume (KD1, KTD1, KTD5).
- **Product authority:** issue #150 (`406labs/player`) and the decisions below.
- **Execution profile:** one pull request from a new branch off `main` to `main`, closing #150. Recheck open pull requests for #150 before implementing and before opening the pull request, since Carlos works on the same issue list. PR #114 (crossfade) also edits `Player.qml`, `Playback.cpp` and `Smoke.cpp`; if it merges first, rebase and run its crossfade checks with the new wheel handling.
- **Stop conditions:** stop and ask if returning focus would take keys away from a panel or text field the user is working in, or if the wheel handler would stop any existing panel or timeline from scrolling.
- **Finishes and ships:** the implementing agent tests on Linux (container) and Windows x64 (VM), opens the pull request and watches CI. It never merges. The owner checks the wheel, the touchpad and the keys on a real GNOME Wayland desktop.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: changed R1, R2, R6, R8 and R10 to match what planning found in the code, and KD5 for the mini player. R1 now applies once Player's window is active, because a drop or a denied Wayland activation leaves another app in front. R2 now covers picture in picture and the mini player and keeps the existing click that closes the episode panel. R6 and R8 describe the mini player, which has no picture, as the whole window with its own volume indicator, as the user chose on 2026-12-19. R10 now names the "Load the next file?" prompt. AE7 to AE10 were added. R9 now limits the control-bar exclusion to the main bar, since the mini player's controls belong to its window (KD5), and the Summary states the active-window condition and the mini player.

### Summary

Once Player's window is active, Space, the arrow keys and the other playback keys work after any file starts, without clicking. A click on the picture brings them back if anything else ever takes them. The mouse wheel over the picture or the audio visualizer raises and lowers the volume in the same 5% steps as the Up and Down keys, and so does the wheel anywhere over the mini player window.

### Problem Frame

In Player 1.4.0 on Ubuntu 26.04 (GNOME, Wayland), a video opened with **Open with… → Player** ignored Space and Left/Right, while **M** and **F8** still worked. Clicking the video did not help. Player had to be restarted. Two later attempts on the same machine worked, so the failure is intermittent. Space and the arrows depend on keyboard focus being inside the player, while **M** and **F8** do not, so focus had ended up somewhere else.

The same user, used to VLC, also expected the mouse wheel over the video to change the volume. No version of Player has done that.

### Key Decisions

- KD1. **Return focus to the player instead of making playback keys window-wide.** It fixes the reported case with a small change that follows the current design. A click on the picture becomes a way back, as R2 specifies, if something else takes focus later. Governs R1, R2, R3. (session-settled: user-approved — chosen over window-level shortcuts for Space and the arrows that yield to text fields and controls: cleaner in principle, but every slider, list, timeline and button would need its own rule and the sync and clip panels could regress)
- KD2. **Fix the keys and add wheel volume in one piece of work.** Both come from the same report and touch the same playback surface. Governs R1–R11. (session-settled: user-directed — chosen over fixing the keys alone with the wheel in a later issue, or doing only the wheel)
- KD3. **The wheel works like VLC.** Over the picture, scrolling up raises the volume and down lowers it, in the same steps as the Up and Down keys. Governs R5, R6. (session-settled: user-approved — the user mostly uses VLC with a mouse)
- KD4. **Touchpads count, by distance.** A two-finger scroll changes the volume once it has moved about as far as one wheel notch. A small brush does nothing. Governs R7. (session-settled: user-directed — chosen over ignoring touchpads, or changing the volume continuously by 1%)
- KD5. **Wherever the picture shows, and the whole mini player.** The wheel changes volume over the video or the audio visualizer in a window, in fullscreen and in picture in picture. The mini player has no picture, so there the whole window counts, and it shows its own brief volume indicator. Governs R6, R8. (session-settled: user-directed — chosen over the video in a window and fullscreen only, or also over the control bar; for the mini player, chosen over a silent change or no wheel there)

### Requirements

**Keyboard**

- R1. Once Player's window is active, playback keys work after any file starts, without a click: Space, Left/Right with or without Shift, Up/Down, comma and period. Files can start from the command line, **Open with** while Player is open or closed, the history screen, the next or previous episode, drag and drop, a recent file, the next-file prompt, or automatic advance. This holds when no panel, modal or text field is being used.
- R2. A single left click on the picture gives keyboard control back to the player. In picture in picture and the mini player, the press that starts moving the window does the same. A double click still toggles fullscreen, and a click while the episode panel is open still closes it.
- R3. A screen that is hidden, such as the history screen once playback starts, can never keep keyboard focus.
- R4. Text fields, sync and clip panels, and modal screens keep their keys while the user is working in them, as today. A file that starts on its own, such as the next file or a crossfade, doesn't take focus from them.

**Wheel volume**

- R5. Scrolling the mouse wheel up over the picture raises the volume by 5% per notch, and scrolling down lowers it, within 0–100%.
- R6. Each change shows the same "Volume N%" or "Muted" card as the Up and Down keys, in a window, in fullscreen and in picture in picture. The mini player shows its own brief volume indicator instead. Scrolling up from mute goes to 5%, as Up does.
- R7. A touchpad scroll changes the volume by one step each time it has moved about the distance of one wheel notch.
- R8. The wheel changes the volume over the video and the audio visualizer in a window, in fullscreen and in picture in picture, and anywhere over the mini player window.
- R9. Areas that already scroll keep scrolling: the history screen, the episode list, the sync and clip timelines and Settings. Over the main control bar and its timeline the wheel does nothing new, including when the bar floats over the picture in fullscreen and picture in picture. The mini player's own controls are part of its window and follow R8.
- R10. While Settings, What's new, the "Load the next file?" prompt or another modal screen covers the player, the wheel doesn't change the volume behind it.
- R11. Horizontal scrolling over the picture does nothing.

### Acceptance Examples

- AE1. Open with while Player is already open
  - **Covers R1.**
  - **Given:** Player is playing a video.
  - **When:** the user opens another video from the file manager with **Open with… → Player**, Player's window is active, and the user presses Space without clicking.
  - **Then:** the new video pauses.
- AE2. Getting the keys back
  - **Covers R2, R4.**
  - **Given:** a video is playing and the user typed in the episode search field.
  - **When:** the user clicks once on the picture and presses Right.
  - **Then:** the episode panel closes, playback moves 10 s ahead and the video keeps playing. A double click instead toggles fullscreen.
- AE3. Wheel steps
  - **Covers R5, R6.**
  - **Given:** the volume is 80%.
  - **When:** the user scrolls the mouse wheel up three notches over the picture, then down one notch.
  - **Then:** the volume reaches 95% and then 90%, and the card shows each value.
- AE4. Touchpad threshold
  - **Covers R7.**
  - **Given:** the volume is 50%.
  - **When:** the user brushes the touchpad with two fingers for less than one notch's distance, pauses, then swipes up the distance of two notches.
  - **Then:** the volume stays at 50% after the brush and ends at 60%.
- AE5. Scrollable panels win
  - **Covers R9.**
  - **Given:** the episode list is open beside the video.
  - **When:** the user scrolls the wheel over the list, then over the picture.
  - **Then:** the list scrolls without changing the volume, and the picture changes the volume.
- AE6. Modal in front
  - **Covers R10.**
  - **Given:** Settings is open over the player.
  - **When:** the user scrolls the wheel.
  - **Then:** the volume does not change.
- AE7. A file starting while Settings is in use
  - **Covers R3, R4.**
  - **Given:** Settings was opened from the history screen and the user is typing in one of its fields while a file is loading.
  - **When:** the file starts and the user keeps typing, then closes Settings and presses Space.
  - **Then:** the typing stays in the field, and after Settings closes Space pauses the video.
- AE8. Fullscreen control bar
  - **Covers R8, R9.**
  - **Given:** a video plays in fullscreen with the control bar hidden.
  - **When:** the user scrolls the wheel over the picture, then moves to the visible bar and scrolls over it.
  - **Then:** the scroll over the picture changes the volume without bringing the bar back, and the scroll over the bar changes nothing.
- AE9. Mini player
  - **Covers R2, R6, R8.**
  - **Given:** an audio file plays in the mini player at 50%.
  - **When:** the user scrolls up one notch over its cover, then presses on the window and presses Space.
  - **Then:** the volume is 55% and the mini player shows it briefly, and Space pauses.
- AE10. Mute and horizontal scrolling
  - **Covers R6, R11.**
  - **Given:** the volume is 0%.
  - **When:** the user scrolls up one notch, then swipes sideways on the touchpad.
  - **Then:** the card shows "Volume 5%", and the sideways swipe changes nothing.

### Scope Boundaries

- Making Space and the arrows window-level shortcuts (KD1).
- Seeking with the wheel or with horizontal scrolling.
- A setting to turn wheel volume off, or to change its step.
- Pausing on a single click.
- Volume above 100%.
- Bringing Player's window to the front when Wayland or the desktop refuses to (R1 applies once it is active).
- Considered and not built:
  - A cap on how fast the wheel can change the volume. The Up/Down keys already repeat at about 30 per second with no cap, and nothing reported a problem. A report of stutter or of crossfade dropping the next track while scrolling would change this.
  - A separate wheel step for touchpads. Adding up the scroll distance to one notch already handles both (KTD5).

### Dependencies / Assumptions

- The reported failure happened once and has not been reproduced. R1 and R2 cover every way focus can leave the player, so the fix doesn't depend on knowing which one failed.
- Wayland, X11, Windows and macOS report wheel and touchpad scrolling differently. R5 and R7 describe the intended feel. macOS and Windows ARM can be checked only in CI.
- No other user has reported either problem. #150 is the only source.

### Sources / Research

- `src/desktop/Player.qml`: `Keys.onPressed` for Space, arrows and Up/Down; `canControl` and `keysBlocked`; `onLoadedChanged` focusing the video; the comment about an invisible search field taking Space and the arrows; the video's double-click and right-click handlers; the root handler that closes the episode panel.
- `src/desktop/History.qml`: the search field takes focus when the screen appears, finishes loading or Ctrl+F is pressed. `src/desktop/Player.qml` creates the screen at startup and hides it once a file has a title.
- `src/desktop/main.cpp` and `src/desktop/DesktopMenus.cpp` (`PlayerApplication::open`): how a later launch hands its file to the running window and asks to activate it.
- `src/desktop/Playback.cpp` (`setVolume`, `resetMedia`, `beginFile`, `fileLoaded`): volume range, the feedback card, and `loaded` going false and back to true on every file start.
- `src/desktop/WaveTimeline.qml`, `src/desktop/SyncDrawer.qml`, `src/desktop/ClipDrawer.qml`: the existing wheel handling.
- `src/desktop/Smoke.cpp`: the key, click and wheel helpers and the focus checks, which skip the single-instance handoff.
- Issue #150 and its focus log from GNOME Wayland.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **A focus guard on the player, not more focus calls at each entry point.** `Player.qml:24` already focuses the video on every file start, and every start path reaches it, so adding calls there would change nothing. The issue's evidence (M and F8 worked, Space and the arrows and a click didn't) fits focus that left the player's own focus scope: a closed popup handing focus to the window's content item, a hidden item, or nothing. The guard watches the window's active focus item and the window becoming active, and acts only while the window is active, since Qt clears active focus when the window deactivates. When focus is outside the player or on a hidden item, and nothing that may hold keys is open (R4), including the tools popup, which is non-modal and lives outside the player's scope, it returns focus to the video on the next event loop turn. Governs R1, R3; instantiates KD1.
- KTD2. **One log line each time the guard acts.** It names the item that held focus. If the failure comes back, the log says what took focus without a new debugging session. It uses a new QML logging category, `player.focus`, so it can be filtered. The app has no logging categories yet.
- KTD3. **A file start doesn't move focus while something holds keys.** The existing file-start focus call skips when a modal, the next-file prompt, a panel being edited or a text field is in use. The guard then returns focus when that state ends, which covers every way it can end. The history screen also releases its search field's focus when it hides, so a later restore can't land there. Governs R3, R4.
- KTD4. **Focus on press, not on tap.** A press handler on the picture focuses the video. A press fires on slow clicks, which a tap handler would drop, and on both clicks of a double click, where refocusing has no visible effect. In picture in picture and the mini player, the shared window-drag area takes the press, so it focuses the video there too. Governs R2.
- KTD5. **One wheel handler on the picture that adds up `angleDelta` to ±120 per step.** Mice, hi-resolution wheels and touchpads all report `angleDelta`, and 120 is one notch, so one accumulator covers R5 and R7 without telling devices apart. It follows the repository's wheel-cover pattern: a mouse area that takes no buttons. The handler:
  - steps through `playback.volume`, as Up/Down do, so the card, mute and saving behave the same (R6);
  - ignores events whose horizontal part is at least as large as the vertical part (R11);
  - ignores momentum events after the fingers lift;
  - treats a scroll with Ctrl, Shift or Alt held like any other, so it still steps the volume;
  - uses the direction the system reports, as VLC does, so natural scrolling follows the system setting;
  - drops any remainder when the direction reverses or after 300 ms without events (AE4).

  It is active when a file is loaded and no modal, settings window or next-file prompt is in front (R10). Unlike the keys, a focused text field doesn't block it. Governs R5, R7, R8, R10, R11; instantiates KD3, KD4.
- KTD6. **The control bar takes wheel events and drops them.** The bar has no handler, so in fullscreen and picture in picture a scroll over it would fall through to the picture. A wheel-only area at the bottom of the bar accepts and ignores them. Governs R9.
- KTD7. **A scroll over the picture doesn't count as pointer activity.** Today every wheel event reveals the controls and the cursor in fullscreen and picture in picture, so the bar could slide under the pointer mid-scroll and stop the change. Wheel events the picture handler consumed no longer restart the controls' idle timer. Wheel events anywhere else keep doing so. Governs R8, R9.
- KTD8. **Buttons over the picture don't keep keyboard focus after a mouse press.** The Skip Intro and Skip Outro button and the next-file prompt's buttons take focus only from Tab, like the existing icon buttons (`focusPolicy: Qt.TabFocus`). A mouse press then leaves focus with the player. Governs R1.
- KTD9. **The mini player gets a brief volume text.** It suppresses the feedback card on purpose. Its own controls show "N%" for about a second after a volume change, from the wheel, keys or menu. Governs R6; instantiates KD5.
- KTD10. **Smoke covers the handoff by calling the handoff entry point directly.** The smoke run skips the single-instance socket, but `PlayerApplication::open` is the code the socket calls, so smoke can exercise it without one. Smoke also skips `app.attach`, so the check calls `attach(player, window)` on the application first; otherwise `open` only stores the file as pending.

### High-Level Technical Design

The focus guard decides on every change of the window's active focus item and on window activation:

```mermaid
flowchart TB
  A[Active focus item changes, or the window becomes active] --> W{Window active?}
  W -- no --> Z[Leave focus alone]
  W -- yes --> B{File loaded?}
  B -- no --> Z[Leave focus alone]
  B -- yes --> C{Modal, settings window, next-file prompt, tools popup, panel editing or text field in use?}
  C -- yes --> Z
  C -- no --> D{Focus inside the player's scope and on a visible item?}
  D -- yes --> Z
  D -- no --> E[Log the item that held focus]
  E --> F[Next event loop turn: focus the video]
```

The wheel accumulator, as directional guidance rather than code:

```text
on wheel event over the picture:
  if not active (KTD5 gate) -> let the event through
  if |dx| >= |dy| or momentum phase -> consume, do nothing
  if direction differs from the remainder's, or 300 ms passed since the last event -> remainder = 0
  remainder += dy
  while |remainder| >= 120: step volume by ±5, remainder -= ±120
  consume the event (no pointer activity, KTD7)
```

### Assumptions

- Qt 6.10 hands focus to the window's content item, not to the previous focus item, when a focus-taking popup closes. This came from recalling Qt's source; the guard covers both outcomes.
- A Flickable that can't scroll further passes wheel events on to the items under it. On narrow windows the episode list overlaps the picture, so a scroll past the end of the list could change the volume. U4 checks this, and if it happens the list consumes its own wheel events.

### Sequencing

U1 → U2 → U3 → U4 → U5 → U6 → U7. Focus work (U1–U3) comes first because it is the reported bug. Wheel work (U4–U6) builds on the picture handlers U2 adds.

---

## Implementation Units

### U1. Focus guard and file-start gating

**Goal:** focus returns to the video whenever it drifts outside the player while nothing else holds keys, and a file start no longer takes keys from a modal or field.

**Requirements:** R1, R3, R4; KTD1, KTD2, KTD3.

**Dependencies:** none.

**Files:**
- `src/desktop/Player.qml`
- `src/desktop/History.qml`
- `src/desktop/PlaybackKeysChecks.inc` (new), included from `src/desktop/Smoke.cpp`

**Approach:**
1. Add the guard to `Player.qml`, reacting to the window's active focus item and active state, with the conditions in KTD1. Reuse `keysBlocked`, `next.visible`, `toolPopup.visible` and the existing `*.editing` flags for "something holds keys", and check `root.Window.active` first. "Inside the player" means the item is `root` or a descendant and is visible.
2. Defer the refocus with a callLater so a popup's exit transition finishes first.
3. Log the previous focus item through a QML `LoggingCategory` named `player.focus` (KTD2).
4. Gate `onLoadedChanged` with the same condition (KTD3).
5. In `History.qml`, clear the search field's focus when the screen hides.

**Patterns to follow:** existing `video.forceActiveFocus()` calls in `Player.qml` (`onShowEpisodesChanged`, `onEditingMediaChanged`, `EqualizerDialog.onEmbeddedChanged`).

**Test scenarios:**
- Covers AE1. After attaching the player and window to the application (KTD10), calling `PlayerApplication::open` with a second file while one plays leaves the video focused, and `keyPress(Qt::Key_Space)` is accepted and pauses.
- Opening and closing the right-click menu leaves the video focused and Space accepted.
- Answering the "Load the next file?" prompt with N starts the next file with the video focused.
- Stepping to the next episode with N and from the episode list leaves Space working once the list closes.
- Covers AE7. With Settings open from the history screen and focus in one of its fields, starting a file keeps focus in the field. Closing Settings puts focus on the video, not on the history search.
- Forcing focus onto the window's content item while a video plays moves it back to the video, and the guard logs one line.
- While the episode search field is focused, the guard leaves focus there.
- With focus in the episode search, deactivating and reactivating the window leaves focus in the search field and logs nothing.
- With the volume popover open, focus stays in the popover and Escape closes it.

**Verification:** every scenario passes in smoke, and the existing check "History releases keyboard focus on playback" still passes.

### U2. Focus on press over the picture

**Goal:** a press on the picture, or on the window-drag area in picture in picture and the mini player, gives the keys back to the player.

**Requirements:** R2; KTD4.

**Dependencies:** U1.

**Files:**
- `src/desktop/Player.qml`
- `src/desktop/WindowGrip.qml`
- `src/desktop/PlaybackKeysChecks.inc`

**Approach:**
1. Add a press handler to the picture area in `Player.qml`, next to the existing double-tap and right-click handlers, that focuses the video without accepting the press, so the episode panel's outside click and the double click still work.
2. In `WindowGrip.qml`, focus the video on press before starting the move, only when the grip belongs to the player window.

**Patterns to follow:** the viewport handlers in `Player.qml`; `ClipDrawer.qml`'s press-to-focus area.

**Test scenarios:**
- Covers AE2. With focus in the episode search, a click on the picture closes the panel, focuses the video, and Right seeks 10 s.
- A double click on the picture still toggles fullscreen.
- In picture in picture, after focus is put elsewhere, a press on the picture focuses the video and Space toggles playback.
- A right click still opens the actions menu.

**Verification:** scenarios pass in smoke; the existing check "outside click dismisses episodes and restores playback focus" still passes.

### U3. Buttons that don't keep focus

**Goal:** pressing Skip Intro or Skip Outro, or a next-file prompt button, with the mouse leaves focus with the player.

**Requirements:** R1; KTD8.

**Dependencies:** none.

**Files:**
- `src/desktop/Player.qml` (the skip segment button)
- the next-file prompt's two `SettingsButton` instances in `src/desktop/Player.qml`. `SettingsButton.qml` itself is shared with the Settings pages, where it stays as is.
- `src/desktop/PlaybackKeysChecks.inc`

**Approach:** set `focusPolicy: Qt.TabFocus` on the skip segment button and on the prompt's two button instances.

**Patterns to follow:** `IconButton.qml` and `SyncButton.qml`, which already use `Qt.TabFocus`.

**Test scenarios:**
- After clicking Skip Intro on a file with an intro, Space is accepted and pauses.
- Tab still reaches the next-file prompt's buttons.

**Verification:** scenarios pass in smoke.

### U4. Wheel volume over the picture

**Goal:** the wheel and the touchpad change the volume over the picture, as R5–R11 describe.

**Requirements:** R5, R6, R7, R8, R10, R11; KTD5.

**Dependencies:** U2.

**Files:**
- `src/desktop/PictureWheel.qml` (new), added to the `qt_add_resources` file list of `player-qt` in `src/desktop/CMakeLists.txt`
- `src/desktop/Player.qml`
- `src/desktop/WheelVolumeChecks.inc` (new), included from `src/desktop/Smoke.cpp`

**Approach:**
1. Build the accumulator in KTD5 as a small component.
2. Place it inside the picture area, after its existing handlers, filling it, so it covers the video, the audio visualizer and the mini player window, while drawers and lists above it keep their wheel events.
3. Bind its gate as KTD5 states.
4. Give it an `objectName` for smoke.

**Patterns to follow:** `SyncDrawer.qml`'s wheel-only mouse area; `WaveTimeline.qml`'s handling of `pixelDelta` and `angleDelta`; `playback.volume += 5` in `Player.qml`.

**Test scenarios:**
- Covers AE3. Three notches up from 80% then one down gives 95% then 90%, and `card("volume", "Volume 90%", true)` holds.
- Covers AE4. Touchpad deltas adding up to less than 120, then 300 ms without events, then deltas adding up to 240, move 50% to 60%.
- A hi-resolution wheel sending four 30-unit deltas raises the volume by exactly one step.
- Reversing direction mid-gesture drops the remainder: 90 up then 90 down changes nothing.
- Covers AE10. From 0%, one notch up shows "Volume 5%". At 100%, a notch up keeps 100% and shows the card.
- Covers AE10. A swipe with a larger horizontal than vertical part changes nothing.
- Covers AE5. A scroll over the episode list scrolls it and leaves the volume unchanged, including past the end of a short list on a narrow window.
- Covers AE6. With Settings open, and with the next-file prompt open, a notch changes nothing.
- A scroll over the history screen, a sync timeline and a clip timeline behaves as before.
- With focus in the episode search, a notch over the picture still changes the volume.
- In picture in picture, a notch over the picture changes the volume and shows the card.

**Verification:** scenarios pass in smoke, and the existing wheel checks (timeline zoom and pan, history page scrolling) still pass.

### U5. Control bar and pointer activity

**Goal:** the wheel over the control bar does nothing, and a scroll over the picture doesn't bring the controls or the cursor back.

**Requirements:** R8, R9; KTD6, KTD7.

**Dependencies:** U4.

**Files:**
- `src/desktop/ControllerRail.qml`
- `src/desktop/main.cpp` (the pointer-activity filter for wheel events)
- `src/desktop/Player.qml`
- `src/desktop/WheelVolumeChecks.inc`

**Approach:**
1. Add a wheel-only area at the bottom of the bar's stacking order that accepts and drops wheel events.
2. Stop counting wheel events that the picture handler consumed as pointer activity. Keep the activity for every other wheel event, since picture in picture's pointer tracking depends on it. The window's event filter runs before QML delivery, so for wheel events it defers `pointerActivity` with a queued call, and the picture handler marks the event as consumed through a `Shell` method during delivery. The queued emission is dropped when the mark is set.

**Patterns to follow:** `SyncDrawer.qml`'s wheel-only area; the existing pointer-activity filter in `main.cpp`.

**Test scenarios:**
- Covers AE8. In fullscreen with the bar hidden, a notch over the picture changes the volume and the bar stays hidden.
- Covers AE8. In fullscreen with the bar shown, a notch over the bar and over the timeline changes nothing.
- In a window, a notch over the bar changes nothing.
- In picture in picture, moving the pointer still reveals the controls.

**Verification:** scenarios pass in smoke; the existing fullscreen and picture in picture control checks still pass.

### U6. Mini player volume indicator

**Goal:** the mini player shows the volume briefly when it changes.

**Requirements:** R6, R8; KTD9.

**Dependencies:** U4.

**Files:**
- `src/desktop/MiniPlayerControls.qml`, or `src/desktop/AudioPresentation.qml` if the controls have no room
- `src/desktop/MiniPlayerChecks.inc`

**Approach:** show "N%" (or "Muted") in the mini player's own controls for about a second after `playback.volumeChanged`, with no card. Keep it within the mini player's current size.

**Patterns to follow:** the timed text in `FeedbackCard.qml`; the mini player's existing labels.

**Test scenarios:**
- Covers AE9. In the mini player at 50%, a notch up over the cover sets 55% and shows "55%", which hides after about a second.
- Covers AE9. A press on the mini player window then Space pauses.
- The existing check that the feedback card stays hidden in the mini player still passes.

**Verification:** scenarios pass in smoke.

### U7. User guide

**Goal:** the guide mentions the wheel.

**Requirements:** R5.

**Dependencies:** U4.

**Files:** `docs/guide.md`

**Approach:** add the wheel to the volume row of the shortcuts table and to the keyboard paragraph.

**Test expectation:** none -- documentation only.

**Verification:** the guide lists the wheel next to ↑/↓.

---

## Verification Contract

| Gate | Command or check | Applies to |
|---|---|---|
| Linux build and unit tests | In the `player-qt-ci:26.04` container with the repo mounted read-only and the `player-qt-build` volume: `cmake -S /src -B /build`, then `cmake --build /build`, then `ctest --test-dir /build` | all units |
| Linux smoke | From `/src/src/desktop`: `xvfb-run -a bash smoke.sh /build/src/desktop/player` (the binary is `player`; `player-qt` in the build volume is stale). Expect the new checks' PASS lines and 700+ PASS lines in total | U1–U6 |
| Windows x64 | `~/.local/share/player-windows/ci.sh qualify` from the repo | all units |
| macOS and Windows ARM | CI on the pull request | all units |
| Manual, GNOME Wayland | Owner: open a video with **Open with** with Player open and closed, press Space and the arrows; scroll the mouse wheel and the touchpad over the picture, in fullscreen and in the mini player | R1, R2, R5, R7, R8 |

---

## Definition of Done

- Every requirement R1–R11 has a passing smoke check or, for R1's window activation, the manual check above.
- Linux CTest and smoke pass in the container, Windows x64 passes in the VM, and CI passes on the pull request.
- The guard's log line appears once per restore and not at all during a normal smoke run's playback steps.
- No experimental or abandoned code remains in the diff, including debugging output beyond KTD2's log line.
- The pull request closes #150 and notes that the original failure could not be reproduced.
