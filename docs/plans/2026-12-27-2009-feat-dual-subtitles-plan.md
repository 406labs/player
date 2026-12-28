---
title: Show two subtitle tracks at once, aligned to each other
type: feat
issue: 185
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
status: planned
execution: code
date: 2026-12-27
---

# Show two subtitle tracks at once

## Goal Capsule

Let viewers show a second subtitle track at the same time as the main one, for example the original language with a translation. Use Player's existing drift detection to keep the second track aligned with the audio when it comes from another release. This is opt-in and off by default. Single-track playback must not change.

- **Objective:** a viewer can read two subtitle tracks at once, the second at the top and in time with the audio, and gets the same pair back on reopening the file or moving to the next episode.
- **Means:** mpv's `secondary-sid` for display (KTD1), a separate `SecondSubtitles` object for the second track's timing and fix offer (KTD3), shared drift-fix logic moved out of `SubtitleSync` (KTD4).
- **Authority:** Product Contract (R1–R6, scope boundaries) > Key Technical Decisions > unit details. Settled decisions (top placement, alignment follows the two timing settings, per-file plus language carry-over) are not reopened.
- **Stop conditions:** stop and report if mpv cannot show a text track as secondary at the top in the CI container, or if R5 cannot hold without changing a single-track check.
- **Execution profile:** one PR against `main`, built and verified in the `player-qt-ci:26.04` container (CTest + full smoke run) before every push.

## Product Contract

### Requirements

- **R1 Opt-in second track.** The subtitle controls offer a "Second subtitle" choice, which is Off by default. Any text or image subtitle track the file has, embedded or external, can be chosen. The main track cannot also be the second track.
- **R2 Placement.** The main track stays where it is today, at the bottom, with the user's position and style settings. The second track shows at the top of the picture. *(session-settled: user-approved — chosen over stacking both at the bottom and over a user setting.)*
- **R3 Alignment.** The second track follows the same timing settings as the main track: **Suggest timing fixes** and **Apply them automatically**.
  - If drift detection against the audio finds the second track out of sync, Player offers the fix, or applies it when automatic fixes are on.
  - The second track's corrections are its own. They never change the main track's timing, and the reverse holds too.
  - *(session-settled: user-approved — chosen over always-automatic alignment and over manual-only alignment.)*
- **R4 Remembering.** The second track is remembered per file. On the next episode Player picks the track with the same language again, as it does for the main track. If no such track exists, the second subtitle stays Off. *(session-settled: user-approved — chosen over this-file-only and over not remembering.)*
- **R5 Unchanged when Off.** With the second subtitle Off, playback, the subtitle menu, the sync panel, saved state and tests behave exactly as today.
- **R6 Everywhere subtitles show.** The second track shows wherever the main one does: window, full screen, picture in picture. In picture in picture and in full screen with the controls showing, it stays clear of the top-edge controls.

### Scope boundaries

- **In scope:** choosing, showing, remembering and auto-aligning the second track.
- **Out of scope:**
  - Manual editing of the second track in the sync panel. The panel keeps working on the main track.
  - A separate style for the second track, beyond what's needed to read it at the top.
  - More than two tracks.

### Acceptance examples

1. A file has English and Spanish subtitles. Choosing Spanish as the second subtitle shows English at the bottom and Spanish at the top, both in time.
2. The second track is an external file from another release, 2 s late. With **Suggest timing fixes** on, Player offers a fix for it. Accepting it brings the top line in step, and the main track's timing is unchanged.
3. The next episode has a Spanish track. It opens with Spanish as the second subtitle again. An episode with no Spanish track opens with the second subtitle Off.
4. With the second subtitle Off, the subtitle menu and the sync panel look and behave as before.

### Success criteria

- Acceptance examples 1–4 hold in smoke checks.
- CTest and the full smoke run pass in the CI container.
- Single-track checks are unchanged.

Product Contract preservation: Product Contract unchanged.

## Planning Contract

### Key Technical Decisions

- KTD1. **Show the second track with mpv's `secondary-sid`.** mpv 0.41 (CI image, Homebrew, MSYS2) draws a secondary text track at the top of the picture with its own `secondary-sub-delay`, `secondary-sub-pos` and `secondary-sub-visibility`. The main track keeps `sid`, `sub-pos`, `sub-delay` and `sub-speed` untouched, so R2 and R5 hold by construction. Each file starts with `secondary-sid=no` and `secondary-sub-delay=0` in the `loadfile` options, as `sid=auto` and `sub-delay=0` already do. *(session-settled: user-approved — top placement.)*
- KTD2. **Track rows carry `secondary`, and `selected` keeps meaning the main track.** mpv marks a secondary track `selected` with `main-selection: 1`. `Playback::listTracks` reads `main-selection` and reports such a row as `secondary: true, selected: false`, so `selectedTrack()`, the menu's check marks, `SubtitleSync` and clip export keep seeing only the main track. A retimed copy of the second track is hidden from the list the same way `renderedSubtitleId` hides the main track's copy.
- KTD3. **A new `SecondSubtitles` object owns the second track's timing.** It mirrors only the quiet half of `SubtitleSync`: read the cues, listen to the audio, offer or apply a fix, undo it. It saves under the second track's own key with `PlaybackRecord::setSubtitleTiming`, which already stores timing per track key, so the two tracks' corrections can never touch each other (R3). It reads `suggestFixes`/`autoFix` from `SubtitleSync` and follows its `optionsChanged`, so the two settings stay one pair. *(session-settled: user-approved — alignment follows Suggest timing fixes / Apply them automatically.)* The sync panel stays on the main track (scope boundary).
- KTD4. **Move the drift-fix decision out of `SubtitleSync` into pure functions.** `SubtitleSync::proposal`, the offer summary text in `offerFix`, and the audio listening in `listen` move to a small `TimingFix` unit used by both objects. The proposal and summary are pure and get CTest coverage. Translation context changes are harmless: the project ships no `.ts` translations.
- KTD5. **Apply second-track timing by rendering a retimed copy.** mpv has no `secondary-sub-speed`, and shifts need a rewritten file anyway (as `SubtitleSync::render` does for the main track). Any non-identity timing writes a retimed SRT (or styled ASS) with `SubtitleTiming::retimeSrt`/`styledSource`, adds it with `sub-add … auto`, and points `secondary-sid` at it. Identity timing removes the copy and points `secondary-sid` back at the original track.
- KTD6. **Remember like the main track, in separate keys.** Per file: `PlaybackRecord::secondSubtitleKey`, stored as `secondSubtitleKey` only when set, with `"off"` after an explicit Off. Across files: `TrackPreferences::rememberSecond` writes `trackChoices/secondSubtitles` (language and type, as `preference()` builds them), gated by the existing **Remember my choice** subtitle switch. `TrackPreferences::preferredSecond(tracks, savedKey, mainId)` returns the saved key's track, else the best language match, never the main track, and 0 (Off) when nothing matches; there is no file-default fallback because Off is the default (R4). *(session-settled: user-approved — per file, carried by language.)*
- KTD7. **The menu gains one row, shown only when there is a second track to choose.** The rail's subtitle page (`Tools.qml`) gets a **Second subtitle: Off/‹label›** row, visible only when the file has at least two subtitle tracks, opening a `second` page with Off plus every track except the main one. A file with zero or one track shows exactly today's menu (R5, AE4).
- KTD8. **Keep the top line clear of top-edge overlays with `secondary-sub-pos`.** `Preferences` gains a `topClearance` (percent of the height) that `Player.qml` binds like `clearance`: in picture in picture and in full screen, while the controls are revealed, it equals the band the feedback card and window grips use at the top. `Preferences::applyPosition` writes `secondary-sub-pos` asynchronously, as it writes `sub-pos`. Image tracks chosen as second stay where the file places them, which mpv documents; this is noted, not worked around.

### Assumptions

- `secondary-sub-pos` uses `sub-pos`'s percentage scale from the top; the exact value for the clearance band is tuned against screenshots during U5.
- A main-track choice equal to the current second track turns the second subtitle Off first, since mpv refuses one track in two slots and R1 forbids it.
- Hiding subtitles with the visibility toggle hides both lines (`secondary-sub-visibility` follows `sub-visibility`).
- Considered and not built: sharing one audio pass between the main and second track's detection. Each listens on its own; the cost is one extra background ffmpeg read on files that use the second subtitle, with no effect on correctness.

### Sequencing

U1 (pure logic) → U2 (Playback selection and memory) → U3 (SecondSubtitles timing) → U4 (menu and fix pills) → U5 (placement clearance) → U6 (smoke checks, docs). U3 needs U1 and U2; U4 needs U2 and U3.

## Implementation Units

### U1. Pure pieces: second-track preference, stored key, timing fix

- **Goal:** the logic that decides which track comes back and what fix to offer exists without mpv.
- **Requirements:** R3, R4, R5.
- **Files:** `src/desktop/TrackPreferences.{h,cpp}`, `src/desktop/PlaybackStore.{h,cpp}`, new `src/desktop/TimingFix.{h,cpp}`, `src/desktop/SubtitleSync.{h,cpp}`, `src/desktop/CMakeLists.txt`, tests `src/desktop/TrackPreferencesTests.cpp`, `src/desktop/PlaybackStoreTests.cpp`, new `src/desktop/TimingFixTests.cpp`.
- **Approach:** add `rememberSecond`/`preferredSecond` (KTD6); add `secondSubtitleKey` to `PlaybackRecord` with decode validation (string or absent), populate and encode that omits it when empty; move `proposal` and the offer summary into `TimingFix` (KTD4), keeping `SubtitleSync` behavior identical.
- **Test scenarios:** Spanish remembered → `preferredSecond` picks the Spanish track; picks nothing when only the main track is Spanish; returns 0 with no Spanish track; saved key wins over language; `"off"` returns 0; remembering off writes nothing. Record round-trips `secondSubtitleKey`; a record without it encodes byte-identical to today; a non-string value is rejected. `TimingFix::propose` on a 2 s late result proposes offset −2 and the summary says "2.0 s late"; a result within 0.3 s proposes nothing; Unclear proposes nothing.
- **Verification:** `ctest` passes, including the new `timing-fix` test.

### U2. Playback: choose, show, restore and carry the second track

- **Goal:** `Playback` can select a second track in mpv, report it, save it and restore it.
- **Requirements:** R1, R2, R4, R5, R6 (display in every mode comes from the single video deck).
- **Files:** `src/desktop/Playback.{h,cpp}`.
- **Approach:** `main-selection` in `listTracks` (KTD2); `secondSubtitleKey`, `secondRenderedId`, a `secondSubtitleId` property and `Q_INVOKABLE chooseSecondTrack(int id)` with an indicator ("Second subtitle · Spanish" / "Second subtitle off"); `chooseTrack(false, id)` clears the second when it equals `id`; `restoreTracks` selects the second after the main; `loadfile` options per KTD1; `resetMedia` clears the new state; the existing `sub-visibility` observer copies the value to `secondary-sub-visibility`, which covers the toggle and every path that turns subtitles back on.
- **Test scenarios:** covered by U6 smoke checks AE1, AE3, AE4.
- **Verification:** build passes; existing smoke checks unchanged.

### U3. SecondSubtitles: the second track's own timing and fix offer

- **Goal:** a late or drifting second track is offered a fix, or fixed automatically, without touching the main track.
- **Requirements:** R3.
- **Files:** new `src/desktop/SecondSubtitles.{h,cpp}`, `src/desktop/main.cpp`, `src/desktop/CMakeLists.txt`, `src/desktop/SubtitleSync.{h,cpp}` (listening moved to `TimingFix`).
- **Approach:** KTD3 and KTD5. Track the second key; load its saved timing; extract cues with `SubtitleSource::extract`; when unadjusted, ≥ 40 lines, video ≥ 5 minutes, Suggest on and not dismissed (its own dismissal key from path + second key), listen and offer; `applyFix` renders and saves under the second key; `undoFix` restores and dismisses; `dismissFix` dismisses. Exposed as context property `secondSubtitles` with `fixState`, `fixSummary`, `timing`.
- **Test scenarios:** U6 AE2.
- **Verification:** AE2 smoke check.

### U4. Menu row and fix pills

- **Goal:** the viewer can choose the second track from the rail and act on its fix offer.
- **Requirements:** R1, R3, R5.
- **Files:** `src/desktop/Tools.qml`, `src/desktop/Player.qml`.
- **Approach:** KTD7 for the menu (`objectName`s `secondSubtitle`, `secondOff`, `second<trackId>`). In `Player.qml`'s `subtitleFix` row add a second pair of pills (`fixSecondSubtitles` "Fix Top Subtitles"/"Undo Fix", `dismissSecondSubtitleFix`) bound to `secondSubtitles`. The row shows when either object has an offer; `fixSubtitles` gets its own `visible: subtitleSync.fixState !== 0`, the new pills the matching `secondSubtitles` bindings, so an offer for one track never shows the other's pill. Names and actions of the existing pills stay the same.
- **Test scenarios:** U6 AE1, AE2, AE4.
- **Verification:** smoke checks; screenshot of the menu.

### U5. Top placement clear of overlays

- **Goal:** the top line stays readable and clear of top-edge overlays in full screen and picture in picture.
- **Requirements:** R2, R6.
- **Files:** `src/desktop/Preferences.{h,cpp}`, `src/desktop/Player.qml`.
- **Approach:** KTD8.
- **Test scenarios:** with two tracks in picture in picture and controls shown, `secondary-sub-pos` > 0; with controls hidden or in a window, 0. Screenshot review of window and full screen.
- **Verification:** smoke check reads the mpv property; screenshots inspected.

### U6. Smoke checks and docs

- **Goal:** acceptance examples 1–4 hold in the smoke run; the desktop guide explains the feature.
- **Requirements:** success criteria.
- **Files:** `src/desktop/smoke.sh` (new `Dual/` fixture folder only), new `src/desktop/DualSubtitlesChecks.inc`, `src/desktop/Smoke.cpp` (one include), `src/desktop/README.md`.
- **Approach:** fixtures in a new `Dual` folder no other check lists: `Dual/Episodes/Episode 1.mkv` and `Episode 2.mkv` with English and Spanish embedded subtitles, `Episode 3.mkv` with English only (AE1, AE3); `Dual/Late/Show.mkv`, six minutes of speech-band bursts with English embedded at the right times, and `Dual/Late/Show.es.srt` 2 s late, loaded by mpv's fuzzy sidecar matching (AE2).
- **Test scenarios:**
  - AE1: choose Spanish as second → `secondary-sid` is the Spanish track, `sid` English, both lines on screen (bright pixels in the top and bottom bands of a capture), screenshot saved.
  - AE2: with Suggest on, `fixSecondSubtitles` appears, the main fix pill does not; clicking it gives the second key an offset near −2 s, the main key's timing stays identity; Undo restores.
  - AE3: next episode opens with Spanish as second; Episode 3 opens with `secondary-sid` no and the global preference kept.
  - AE4: on a single-track file the subtitle page shows no `secondSubtitle` row and the same rows as before; the sync panel shows the main track.
- **Verification:** full smoke run passes in the CI container.

## Verification Contract

- Build and test in the CI container with the build volume `player-qt-build-dual-subtitles`: `cmake -S /src -B /build && cmake --build /build && ctest --test-dir /build`, then `xvfb-run -a bash smoke.sh /build/src/desktop/player /out/shot.png`. All CTest tests and every smoke check pass; the two known flaky checks may be rerun once.
- Inspect at least the AE1 two-line capture and a full-screen or picture-in-picture capture.
- No Windows macro names (`near`, `far`, `min`, `max`) as identifiers.

## Definition of Done

- U1–U6 done, CTest and smoke green in the CI container, screenshots checked.
- Single-track behavior and saved records unchanged when the second subtitle is Off.
- No dead code from abandoned approaches left in the diff.
- PR "Show two subtitle tracks at once" open against `main`, starting with "Closes #185.".
