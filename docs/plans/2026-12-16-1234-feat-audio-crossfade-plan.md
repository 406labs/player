---
title: Audio Crossfade - Plan
type: feat
date: 2026-12-16
topic: audio-crossfade
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Audio Crossfade - Plan

## Goal Capsule

- **Objective:** Music keeps going from one track to the next without a silence, for as long or as short a blend as the listener wants.
- **Means:** mpv players that take turns, with fades made by audio filters (KTD1, KTD2).
- **Product authority:** issue #90 (`406labs/player`) and the decisions below.
- **Open blockers:** implementation waits until #102 (audio sync) and #104 (equalizer) merge. Both change the playback code this feature needs, and crossfade has to apply the equalizer to two tracks. Planning can go ahead.
- **Execution profile:** one pull request from `feat/audio-crossfade` to `main`, closing #90. Start by merging `main` once #102 and #104 are in, then recheck this plan against the code and recheck open pull requests for #90.
- **Stop conditions:** stop and ask if returning to the first player for videos can't keep their rendering and settings as they are, or if a blend leaves an audible gap on Windows.
- **Finishes and ships:** the implementing agent tests on Linux and Windows x64, opens the pull request and watches CI. It never merges. The owner judges the blend by ear.

---

## Product Contract

Product Contract preservation: changed R4 and AE1. The user confirmed on 2026-12-16 that the next track starts at its saved position when it has one, and that a blend at high volume dips slightly instead of distorting. The plan review added the same dip while the equalizer boosts a band, for the same reason. The deferred questions are resolved in the Planning Contract.

### Summary

**Settings → Playback → Audio** gains a **Crossfade** control from 0 to 12 seconds. When a track has that much time left, the next one starts and the two blend at an even volume. At 0, the default, tracks change as they do today.

### Problem Frame

When a track ends, Player opens the next one, and there is a silence in between. At a party, at work or during exercise, that gap breaks the mood. Nothing in Player can remove it.

### Key Decisions

- **Blend only when Player already loads the next track by itself.** The other choices ask or stop at the end, so there is nothing to blend into. Governs R3, R4. (session-settled: user-approved — the issue requires respecting the next-file setting)
- **Blend only at the natural end.** Next and Previous stay immediate. Governs R5. (session-settled: user-approved — chosen over blending on every change of track)
- **Player shows the new track as soon as the blend starts.** Governs R6. (session-settled: user-approved — stated in the confirmed scope)
- **Short tracks get a shorter blend,** up to half of the shorter one, so a track finishes fading in before it starts fading out. Governs R8. (session-settled: user-approved — stated in the confirmed scope)
- **Off by default.** Nobody's playback changes until they choose it. Governs R1. (session-settled: user-approved — stated in the confirmed scope)

### Requirements

**Setting**

- R1. The Audio page has a Crossfade control from 0 to 12 seconds in whole seconds, with 0 shown as off. It starts at 0.
- R2. Player remembers the value between launches. Restoring the playback defaults returns it to 0.
- R3. When the next-track setting isn't **Always load next**, the control says that crossfade needs it.

**Blending**

- R4. With a value above 0 and **Always load next**, the next audio track in the folder starts when the current one has that many seconds left. The current track fades out while the next fades in, and the combined loudness stays even. Above 89% volume, or while the equalizer boosts a band, it dips slightly in the middle, because two loud tracks would distort. The next track starts where Player would open it today, which is its saved position if it was left partway. Without a next audio track, the current one plays to its end without fading.
- R5. Next, Previous, opening a file and choosing another track change at once, as today.
- R6. When the blend starts, the title, cover, time, visualizer and system media controls show the new track. The outgoing track counts as played to the end in History.
- R7. At 0, tracks never overlap and play as they do today.
- R8. The blend is never longer than half of the shorter track.
- R9. Videos never blend with anything.

**Control during a blend**

- R10. Pause, resume, volume, mute and the equalizer affect both tracks. A paused blend continues from the same point.
- R11. Seeking or changing the track during a blend ends the outgoing track at once. The new track plays at its normal level.
- R12. If the next track can't be played, the current one isn't cut short, and Player reports the problem as it does today.

### Key Flows

- F1. One track into the next
  - **Trigger:** a track reaches its last seconds with crossfade on and **Always load next** chosen.
  - **Steps:** Player prepares the next track ahead of time; the blend starts; the screen shows the new track; the old one fades out and stops; the new one continues.
  - **Outcome:** no silence and no change in overall loudness.
  - **Covered by:** R4, R6, R8

### Acceptance Examples

- AE1. A normal blend
  - **Covers R4, R6.**
  - **Given:** crossfade is 5 seconds, **Always load next** is chosen, and two three-minute tracks share a folder. The second was never played.
  - **When:** the first reaches 2:55.
  - **Then:** the second starts from 0:00 and its title appears. At 5 seconds only the second is heard, with no silence at any point.
- AE2. Player has to ask
  - **Covers R3, R4.**
  - **Given:** crossfade is 5 seconds and the setting is **Ask every time**.
  - **When:** a track ends.
  - **Then:** it plays to the end at full level, and nothing else starts until the listener answers.
- AE3. Very short clips
  - **Covers R8.**
  - **Given:** crossfade is 12 seconds and three clips of 4 seconds each follow one another.
  - **When:** they play in order.
  - **Then:** each blend lasts 2 seconds and no more than two clips are heard at once.
- AE4. Pausing in the middle
  - **Covers R10.**
  - **Given:** a 6-second blend is 3 seconds in.
  - **When:** the listener pauses for a minute and resumes.
  - **Then:** both tracks stop, and then finish the remaining 3 seconds.
- AE5. Seeking in the middle
  - **Covers R11.**
  - **Given:** a blend is in progress.
  - **When:** the listener moves to 1:00 in the new track.
  - **Then:** the old track stops, and the new one plays from 1:00 at its normal level.

### Scope Boundaries

- Blending on Next or Previous.
- Skipping silence at the end or start of tracks.
- Matching loudness between tracks.
- Leaving out albums whose tracks run into each other. Those listeners can set 0.
- Playing without a gap and without a blend.
- Shuffle or playlists. The next track stays the next one in the folder.

### Dependencies / Assumptions

- Two mpv players can overlap. In a test on Ubuntu through PipeWire, the second track was heard 41 ms after it was started, and the combined level stayed within 1% during a 3-second fade. Windows and macOS aren't tested.
- The equalizer (#104) must be available for both tracks.
- Player handles one file at a time today, so this is a large change inside playback.

### Sources / Research

- `src/desktop/Playback.cpp` (`scanFolder`, `open`, `fileLoaded`, `resetMedia`): how the next track is found after the current one ends, and how a file is opened.
- `src/desktop/Playback.h` (`handle()`): the single mpv handle. Navigation, preferences, subtitles, clip export and the video surface use it directly.
- `src/desktop/AudioPage.qml` and `src/desktop/DefaultPlayerCard.qml`: the Audio page and its next-track setting.
- `src/desktop/AudioPresentation.qml`, `src/desktop/AudioVisualizer.cpp` and `src/desktop/DesktopMedia.cpp`: what shows the current track.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **Players take turns.** `Playback` keeps a first player and creates others when a blend is prepared. While one plays, another loads the next track, paused. When the blend starts, it becomes the active one, and `handle()` returns it, so navigation, chapters and clip export keep working. Handing the outgoing sound to a helper player instead would leave a seam in it. Prepare in any player that is silent, and create a third if neither of two is: with very short tracks, the next one must load while two are still heard. No more than two are ever heard at once.
- KTD2. **Filters make the fades.** Each player gets a labelled `afade` filter placed by the track's own time: out over the last seconds of one, in over the first seconds of the other. In a test, the combined level stayed even, pausing both players stopped the fade, and a busy interface can't disturb it. A timer that changes the volume has none of these properties. A fade in silences everything before its start, so remove it when the outgoing track ends and before any seek. To move a fade, write the filter again, because a seek restores values sent with `af-command`. Covers R4, R10, R11.
- KTD3. **Videos always use the first player.** The video surface, rendering profile and subtitle style belong to it. `VideoSurface` and `Preferences` use a new `videoHandle()` instead of `handle()`. Opening a file in any way other than a blend stops the other players and returns to the first. Covers R5, R9.
- KTD4. **Prepare 10 seconds before the blend,** or at once when less is left. Find the next audio file with the rules autoplay uses today. Then, in this order: load it paused, read its tracks and saved choices into separate state, choose its audio track and delay, add the equalizer and the fade, seek exactly to its start position, and wait for the seek. Without that last seek, mpv plays the sound it buffered before the fade at full level. Discard the track if it has a real video, or if the setting, the next-track choice, the current file or the clip editor changes. If it fails to load, remove the fade out and let the current track end as it does today. Covers R4, R9, R12.
- KTD5. **Start the blend from the playing track's position.** The length is the smallest of the setting, half of what remained of the current track from where it started, and half of what remains of the next one from its start position. Start when the remaining time is that length or less, only while playing and with no seek, scrub or timing drag in progress. After a late start, such as a seek into the last seconds, fit both fades to the time left, and skip the blend below half a second. When mpv corrects the duration, move the fade. If the track ends before a blend starts, continue as today. Covers R4, R8.
- KTD6. **Choose the fade shape by how loud the sound can get.** Use equal-power curves (`qsin`), which keep the loudness even, up to 89% volume with no boosted band. Otherwise use linear curves (`tri`), which can't exceed full level when added. With the equalizer, a boosted track can reach full level at any volume above 50%. In a test with two loud passages and no equalizer, equal power at 100% volume put 5% of the samples over full level, and none at 80%. Choose again if the volume or the equalizer changes before the blend starts. Covers R4.
- KTD7. **Every player follows the sound settings at all times.** Each has its own `AudioEqualizer`. Volume, mute and equalizer levels go to all of them, also while one is prepared or idle, so the next track never starts at an old level. Pausing goes to the players that are heard. Covers R10.
- KTD8. **Ignore the outgoing player's events, except its end, its errors and audio output changes for its own equalizer.** Property changes from it must not move the position or state of the new track.
- KTD9. **Hand over in a fixed order.** Save the outgoing track and emit `mediaChanging` while `handle()` still returns its player, because panels clean up through it. Then switch, adopt the prepared state and emit `mediaReady`. Don't end the outgoing equalizer until its player stops.
- KTD10. **One function stops the other players.** Showing History, opening a file, dragging the timeline, load errors and quitting all use it. Quitting also clears every wakeup callback. Covers R11.

### High-Level Technical Design

```mermaid
sequenceDiagram
  participant A as Player A (current)
  participant P as Playback
  participant B as Player B (next)
  P->>B: 10 s before the blend: load next track, paused, with a fade in
  P->>A: add a fade out over its last seconds
  B-->>P: loaded, tracks and duration known
  Note over A,B: A reaches the start of the blend
  P->>P: save A as played, show B's track
  P->>B: resume
  Note over A,B: both play, volume, pause and equalizer reach both
  A-->>P: end of file
  P->>A: stop
```

```mermaid
stateDiagram-v2
  [*] --> Single
  Single --> Prepared: 10 s before the blend, next track loads
  Prepared --> Single: setting, choice or file changes, or loading fails
  Prepared --> Blending: start of the blend
  Blending --> Single: outgoing track ends, remove the fade in
  Blending --> Prepared: short tracks, the next one loads in a silent player
  Blending --> Single: seek, stop the outgoing track and remove the fade in
  Blending --> Single: another file or History opens, stop the others and use the first player
```

### Assumptions

- A track seen as ending at 3:00 ends close to that. Some old MP3 files report a wrong duration. If one ends early there is no blend.
- Two players of the same app can share the output device on Windows and macOS. Both mix in shared mode by default.
- Raising the volume or boosting a band during a blend can briefly exceed full level, because the curve is chosen when the blend is prepared.

---

## Implementation Units

### U1. Second player and handover

- **Goal:** `Playback` can prepare the next audio file in another player and make it the current one without a gap.
- **Requirements:** R4, R5, R6, R8, R9, R11, R12; F1; AE1, AE3, AE5; KTD1, KTD2, KTD3, KTD4, KTD5, KTD6, KTD8, KTD9, KTD10.
- **Dependencies:** #102 and #104 merged.
- **Files:** `src/desktop/Crossfade.h`, `src/desktop/Crossfade.cpp`, `src/desktop/CrossfadeTests.cpp` (new); `src/desktop/Playback.h`, `src/desktop/Playback.cpp`, `src/desktop/VideoSurface.cpp`, `src/desktop/Preferences.cpp`, `src/desktop/CMakeLists.txt`, `src/desktop/smoke.sh`, `src/desktop/AudioChecks.inc`.
- **Approach:** put the blend length, curve choice and filter text in `Crossfade`, so they can be tested alone. In `Playback`, separate creating and configuring a player from the constructor, and separate reading a loaded file's tracks, tags and saved choices from starting it, so an already loaded track can be adopted. Extract the search for the next audio file from `scanFolder`. Mark the outgoing track as finished the way `finishPlayback` does before resetting the state.
- **Execution note:** first make the split with one player and see every existing check pass. Then add the second player.
- **Test scenarios:**
  - Lengths: 5 s between long tracks gives 5 s. Covers AE3: 12 s between 4-second clips gives 2 s. A next track with 8 s left from its saved position gives at most 4 s, and so does a current one resumed with 8 s left. A setting of 0 or an unknown duration gives no blend.
  - Recorded through mpv, the fade out plus the fade in of steady sounds keep their combined power within 0.5 dB at 80% volume. At 100%, and at 80% with Bass boost, two full-level sounds never add up to more than full level.
  - Covers AE1. In the app, with a 6 s blend and two tracks, the second track becomes the current one 6 s before the first ends, plays from its start, and the first is marked as played. Pause inside the blend to check that both players hold a track, so a slow machine can't miss it. Later, only the second plays.
  - Three 4-second tracks in a row blend twice. No more than two players are unpaused at once.
  - A track resumed from its saved position blends in, the blend finishes, and seeking to before that position is heard at full level. The player has no fade left.
  - Seeking to 2 s before the end with a 6 s setting gives a 2 s blend. Dragging the timeline through the end starts none until it is released.
  - Covers AE5. Seeking in the new track during a blend stops the old one and leaves no fade on the new one.
  - Next, Previous, showing History and opening a video during a blend stop both sounds. The video draws, and it has the rendering profile and subtitle style chosen while the second player was active.
  - A next file that can't be decoded doesn't start a blend. The current track plays to its end at full level, and then Player behaves as today.
- **Fixtures and access:** the current `.m4a` files are silent, so add audible ones for level checks. `Smoke.cpp` reads the players through a const accessor that the app also uses to apply settings to all of them.
- **Verification:** the existing smoke checks pass unchanged, and the new ones pass with real mpv and ffmpeg.

### U2. Controls during a blend

- **Goal:** pausing, volume and the equalizer act on everything the listener hears.
- **Requirements:** R10; AE4; KTD6, KTD7.
- **Dependencies:** U1.
- **Files:** `src/desktop/Playback.h`, `src/desktop/Playback.cpp`, `src/desktop/ClipExport.cpp`, `src/desktop/AudioChecks.inc`.
- **Approach:** send these to every player from one place, so a later control can't forget one. `ClipExport` pauses through the handle today, so move it to the shared function. Media keys already go through the same functions.
- **Test scenarios:**
  - Covers AE4. Pausing halfway through a blend stops both positions. After resuming, the blend finishes its remaining time.
  - Setting the volume to 40, muting and unmuting during a blend change both players.
  - Choosing Bass boost during a blend gives both players its levels.
  - Changing the volume and the equalizer before a blend, with the next track already prepared, reaches that track and updates its curve.
  - Opening the clip editor during a blend pauses both.
  - Changing the setting to 0 during a blend lets that blend finish and prevents the next one.
- **Verification:** the checks read the state of both players, not only the active one.

### U3. Setting

- **Goal:** the listener can choose the length and understands when it applies.
- **Requirements:** R1, R2, R3, R7; AE2.
- **Dependencies:** U1.
- **Files:** `src/desktop/Preferences.h`, `src/desktop/Preferences.cpp`, `src/desktop/AudioPage.qml`, `src/desktop/SettingsSlider.qml`, `src/desktop/PreferencesChecks.inc`, `src/desktop/AudioChecks.inc`.
- **Approach:** add a **Crossfade** card between the visualizer and the equalizer, with one `SettingsSlider`. Putting it higher would push the visualizer choices out of the smallest window, where all four must fit. It goes from 0 to 12 seconds and shows "Off" at 0. While **When a track finishes** isn't **Always load next**, a secondary line says "Choose Always load next above to use crossfade." The slider stays enabled, so the order in which the two are set doesn't matter. Save it next to the equalizer settings and reset it in `resetPlayback()`.
- **Test scenarios:**
  - It starts at Off. Arrow keys change it by 1 second, and it stops at 12. The value is saved, and a new `Preferences` object reads it. Invalid saved values load as valid ones.
  - The hint appears for the three other choices and disappears with **Always load next**. The video page shows no crossfade.
  - Covers AE2. With 5 s and **Ask every time**, a track plays to its end at full level, the prompt appears and no second player runs.
  - With 0, the existing autoplay checks pass unchanged and no second player is created.
  - **Restore all playback defaults** returns it to Off.
- **Verification:** the settings checks pass at the normal and the smallest window size.

### U4. Documentation and a version to listen to

- **Goal:** users can find crossfade, and the owner can hear it before merging.
- **Requirements:** R1, R3.
- **Dependencies:** U2, U3.
- **Files:** `src/desktop/README.md`.
- **Approach:** add a paragraph under "Audio-only playback" that names the needed next-track setting. Prepare a copy to listen to outside the repository, as for the equalizer.
- **Test expectation:** none, documentation only. Check each instruction against the built app.

---

## Verification Contract

| Check | How | Covers |
|---|---|---|
| Linux build, CTest and `smoke.sh` under Xvfb | `player-qt-ci:26.04` with the `player-qt-build` volume, repository mounted read-only, no package installs | U1–U3 |
| A real blend | record the app on a virtual PipeWire output with two loud tracks at 80% and 100%: no silence, even level at 80%, no sample over full level | U1, U2 |
| New checks can fail | remove the curve choice, the fade removal, the stop on seek and the pause of the second player one at a time and see a check fail | U1, U2 |
| Windows x64 | `~/.local/share/player-windows/ci.sh` on the implementing machine | U1–U3 |
| macOS and Windows ARM | the `Player desktop` workflow on the pull request | U1–U3 |
| How it sounds | the owner, with their own music | U1 |

## Definition of Done

- R1–R12 work and AE1–AE5 have passing tests.
- With crossfade off, Player creates no other player and every existing check passes unchanged.
- Linux and Windows x64 pass locally, and all CI jobs pass on the pull request.
- The README describes crossfade.
- No abandoned code or test-only hooks remain in the diff.
- The pull request closes #90 and says what wasn't heard on real devices. It isn't merged by the agent.
