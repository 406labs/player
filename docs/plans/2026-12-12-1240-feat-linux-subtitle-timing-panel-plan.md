---
title: Linux Subtitle Timing Panel - Plan
type: feat
date: 2026-12-12
topic: linux-subtitle-timing-panel
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Linux Subtitle Timing Panel - Plan

## Goal Capsule

- **Objective:** Linux users can line subtitles up with speech, fix gradual drift, and save a corrected subtitle file, as on macOS, instead of only nudging timing blind with **[ / ]**. This plan covers the subtitle timing panel (part A). Visual subtitle sync with a waveform (part B) gets its own plan and ships in the same pull request; it is not active scope here.
- **Product authority:** the repository owner. Behavior and wording follow the macOS subtitle timing panel (`docs/guide.md`, "Subtitle timing") unless a requirement below says otherwise.
- **Means:** a GTK side panel over the shared subtitle timing logic already in `PlayerModel` (KTD1–KTD4).
- **Execution profile:** one pull request together with part B, from a new branch created from `main`; commit part A locally and open the PR only once part B is implemented. Linux only, except the shared process-stop helper (KTD6), which keeps macOS behavior.
- **Stop conditions:** stop and ask if a requirement needs a change to shared `PlayerModel` behavior (which would also change macOS), or if a needed GTK/libadwaita API is missing on GTK 4.14 / libadwaita 1.5.
- **Container checks:** the local `player-ci:noble` image with the `player-build` volume; no apt inside the containers.
- **Finishes and ships:** the implementing agent builds and tests in that image and commits part A. The owner checks the panel's look in GNOME. The pull request opens after part B.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: changed: R2, AE5 and the panel-placement Key Decision — the shared model already makes the episode sidebar and the subtitle panel exclusive, and the owner chose to keep that over allowing both. The three Deferred-to-Planning questions are answered by KTD2 (container), KTD3 (export picker) and KTD1 (model state); they were removed.

### Summary

The Linux player gains the macOS subtitle timing panel on the right of the video, opened with **Ctrl+Alt+S**, the menus or the right-click menu. It shows the track's transcript with the current line, lets the user search a spoken line and match it to the paused time, fix drift with a second point, see and reset subtitle and audio timing, and export synced SRT or ASS/SSA. Embedded subtitle tracks get a transcript through the bundled ffmpeg.

### Problem Frame

On Linux, subtitle timing can only be nudged in 0.1-second steps with **[ / ]** (and audio with **Shift+[ / Shift+]**), with no transcript to aim at. There is no way to align a known line, correct subtitles that drift over an episode, or take a corrected file to another player. The macOS app has all of this in its subtitle timing panel, and the logic behind it (`matchSelected`, `resetSync`, `exportSubtitles`, transcript loading) is shared in `PlayerModel`. On Linux the transcript extraction is switched off (`transcriptExtraction: false` in `LinuxEnvironment`), so embedded tracks could not show text even with a panel.

### Key Decisions

- **Two plans, one pull request.** The panel (this plan) and visual subtitle sync (its own plan) ship together. (session-settled: user-directed — chosen over one plan with two pull requests, two separate pull requests, or one plan and one pull request: the user wanted each part planned on its own but reviewed together)
- **Follow the macOS panel's content and wording.** Same sections, labels and behavior; only the container is GTK. Governs R3–R11.
- **The panel sits on the right, the episode sidebar stays on the left, and only one is open at a time.** Mirrors macOS, where the shared model already closes one when the other opens. Governs R1, R2. (session-settled: user-directed — chosen over both open at once, which would change the shared model and macOS, or a Linux-only exception)
- **Turn on transcript extraction on Linux.** The AppImage already bundles ffmpeg; a source build uses the system's, and without ffmpeg the panel still nudges and saves timing. Governs R5.

### Requirements

**Opening the panel**

- R1. **Ctrl+Alt+S**, a menu item and the video's right-click menu toggle the subtitle timing panel on the right side of the player, beside the video; it appears in the help list of shortcuts.
- R2. The panel works in a window and in fullscreen, and keeps the controls and cursor visible while open, as on macOS. Opening it closes the episode sidebar, and opening the episode sidebar closes it.

**Transcript**

- R3. The panel lists the selected subtitle track's lines, highlights the latest line that has started (with saved offset and drift applied) as **Now**, and keeps it highlighted through gaps until the next line starts.
- R4. The list follows playback once per line change; scrolling or selecting a line pauses following until **Follow playback** is chosen.
- R5. Text subtitle tracks, external and embedded, show their lines; embedded tracks are read with ffmpeg. Image-based tracks, or no ffmpeg, show the macOS message that timing can still be adjusted and saved.
- R6. Search matches lines containing all typed words in any order, ignoring punctuation, accents and capitalization, with partial words; results stay in place while typing.

**Matching and drift**

- R7. With a line selected, **Match to [time]** sets the offset so that line starts at the paused time, applies immediately, and saves for that file and track.
- R8. After a first match, **Match second point to fix drift** on a line farther into the video fits a linear correction through both points; an unsuitable second point shows the macOS notice.

**Timing values**

- R9. The panel shows the current subtitle offset (and drift when set) and audio timing, with **−0.1s / +0.1s** for subtitles and reset buttons for subtitle and audio timing.

**Export**

- R10. **Export synced subtitles → Synced SRT** writes the corrected track to a file the user picks; **Synced ASS/SSA (preserve styling)** is offered for ASS/SSA tracks.
- R11. The original subtitle file is never modified.

### Acceptance Examples

- AE1. **Covers R3, R7.** With an external SRT that is 2 s late, the user pauses when a line is spoken, searches two of its words, selects it and clicks **Match to 12:34**; subtitles line up and reopening the file keeps the correction.
- AE2. **Covers R8.** Subtitles that drift from 0 s at the start to 3 s late at the end are matched at an early and a late line; lines in the middle then line up too.
- AE3. **Covers R5.** An MKV with an embedded SRT track shows its lines; an embedded PGS (image) track shows the "no readable text" message and still allows **−0.1s / +0.1s**.
- AE4. **Covers R10, R11.** Exporting Synced SRT writes a new file with shifted times; the original SRT is unchanged.
- AE5. **Covers R2.** In fullscreen with the episode sidebar open, **Ctrl+Alt+S** opens the panel on the right, closes the episode sidebar, and the controls stay visible until the panel closes.

### Scope Boundaries

- Visual subtitle sync (waveform, dragging, snapping, undo): part B, its own plan, same pull request.
- Subtitle styling (font, size, outline), which needs mpv 0.38 on Linux.
- Online subtitle search (OpenSubtitles).
- Changes to the macOS panel.
- The flaky `HistoryStillTests` race on macOS.

### Dependencies / Assumptions

- The shared `PlayerModel` subtitle timing API (`selectedCue`, `matchSelected`, `nudge`, `resetSync`, `resetAudioSync`, `exportSubtitles`, transcript state) behaves the same on Linux; the planner confirms which pieces are macOS-only presentation.
- Panel open/close animation follows GTK and libadwaita conventions rather than reproducing the macOS 200 ms reveal exactly.

### Sources / Research

- `docs/guide.md`: "Subtitle timing" (macOS behavior and wording), "Keyboard" (⌥⌘S), and the Linux section noting subtitle timing is macOS-only.
- `Sources/PlayerPresentation/PlayerModel.swift`: `nudge`, `resetSync`, `matchSelected`, `exportSubtitles`, transcript loading gated by `capabilities.transcriptExtraction`.
- `Sources/PlayerGTK/LinuxEnvironment.swift`: `transcriptExtraction: false`.
- `Sources/PlayerGTK/PlayerCommands.swift`: existing **[ / ]**, **Shift+[ / ]**, **Ctrl+Shift+O** and **S** commands.
- `Sources/PlayerGTK/EpisodeSidebar.swift`: the left `AdwOverlaySplitView` sidebar.
- macOS views: `Sources/Player/SubtitleTranscriptView.swift`, `SubtitleSearchView.swift`, `SubtitlePanePresentation.swift`.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **Drive everything from existing model state; keep follow-playback in the view.** The panel reads and writes `showSubtitles`, `transcriptRows`, `search`, `currentCueID`, `selectedCueID`, `transcriptStatus`, `sync`, `audioDelay`, `hasFirstAnchor`, `canExportStyledSubtitles` and `exportingSubtitles`. It calls `matchSelected(secondPoint:)`, `nudge`, `resetSync`, `resetAudioSync` and `exportSubtitles(preserveStyles:)`. No shared-model edits. "Following" is panel state, as in macOS `SubtitleTranscriptView` (it pauses on scroll or select, and is disabled while searching). Instantiates R3–R11.
- KTD2. **A second `AdwOverlaySplitView` with the sidebar at the end.** It wraps the existing episode split view, so the layout reads episodes | video | subtitle panel. It follows the `EpisodeSidebar` pattern: a fixed width near macOS's 321 pt, its own `ObservationBridge`, and a bound `show-sidebar`. Fullscreen keeps working because both sidebars wrap the overlay that `fullscreenChanged` leaves alone. `hideIdleControls` treats an open panel like a hovered control, so controls and cursor stay visible. Instantiates R1, R2.
- KTD3. **Export goes through the existing `LinuxFilePicker.pickSaveLocation`.** `exportSubtitles` already calls `environment.filePicker.pickSaveLocation` with a suggested `<name>.synced.<ext>`. The panel offers Synced SRT always and Synced ASS/SSA when `canExportStyledSubtitles`. Instantiates R10, R11.
- KTD4. **Wording is copied from the macOS panel.** The labels, help text and status messages in `Sources/Player/ContentView.swift` and `SubtitleTranscriptView.swift` are reused verbatim, held in a `SubtitleTimingText` enum so tests pin them. Instantiates R3–R10.
- KTD6. **One shared "stop this child process" helper, SIGKILL on Linux.** `PlayerModel.cancelExtraction` stops its ffmpeg with `terminate()`, which never reaches a child started from a dispatch queue on Linux (`docs/solutions/runtime-errors/linux-process-terminate-never-reaches-children-started-from-dispatch-queues.md`). Turning extraction on would leave ffmpeg runs going after every quick track switch. Move `HistoryStill.stop(_:)` into a public `PlayerCore` helper, which keeps `terminate()` on macOS, and use it in `cancelExtraction` and `HistoryStill`. Part B's waveform decoder reuses it. Instantiates R5.
- KTD5. **Transcript extraction turns on in `LinuxEnvironment.capabilities`.** `ExternalTool.path("ffmpeg")` already finds the AppImage's bundled ffmpeg or the system one; without it, the model keeps its "no readable text" status and nudging still works. Instantiates R5.

### Assumptions

- GTK 4.14's `GtkListBox` (or `GtkListView` with a string model) handles a few thousand transcript rows with acceptable scrolling; if not, the executor switches to the list view.
- `ObservationBridge` change delivery is fast enough for the Now highlight to track playback once per cue change, as it does for the episode sidebar.

### Risks

| Risk | Mitigation |
|---|---|
| Cancelling extraction leaves ffmpeg running on Linux | KTD6's shared stop helper, with its own timing test. |
| Turning on extraction runs ffmpeg for every embedded track selection | The model already runs it on a background queue and cancels stale runs (`cancelExtraction`). macOS has the same behavior. |
| Two nested overlay split views fight for width in small windows | Only one sidebar is open at a time (R2), so only one takes width. |
| The panel's look cannot be checked headlessly | The text and model behavior are covered by tests. The owner checks the look in GNOME before the PR is merged. |

---

## Implementation Units

### U1. Open subtitle timing on Linux and read embedded tracks

**Goal:** Linux has the command, menus and shortcut that toggle the panel, and transcript extraction is on.

**Requirements:** R1, R5; KTD5.

**Dependencies:** none.

**Files:**
- `Sources/PlayerGTK/PlayerCommands.swift` (a `subtitle-timing` command, **Ctrl+Alt+S**, in the audio and subtitles group and help)
- `Sources/PlayerGTK/PlayerMenus.swift`, `Sources/PlayerGTK/ControlsBar.swift` (menu, right-click and subtitle-menu entries)
- `Sources/PlayerGTK/LinuxEnvironment.swift` (`transcriptExtraction: true`)
- `Sources/PlayerCore/ChildProcess.swift` (new: the shared stop helper), `Sources/PlayerCore/HistoryStill.swift`, `Sources/PlayerPresentation/PlayerModel.swift` (`cancelExtraction` only)
- `Tests/PlayerCoreTests/ChildProcessTests.swift` (new)
- `Tests/PlayerGTKTests/PlayerCommandsTests.swift`, `Tests/PlayerGTKTests/PlayerMenusTests.swift`, `Tests/PlayerGTKTests/LinuxEnvironmentTests.swift`

**Approach:**
1. Add the command next to the other subtitle commands, enabled when media is loaded, toggling `showSubtitles`.
2. Add it to the menus the other subtitle commands appear in, and to the subtitle menu in the controls bar.
3. Flip the capability and update the capability test.
4. Add the stop helper (KTD6), switch `HistoryStill` and `cancelExtraction` to it, and keep macOS on `terminate()`.

**Patterns to follow:** the `episodes` command (Ctrl+E) and its menu entries; existing `PlayerCommandsTests`.

**Test scenarios:**
- Ctrl+Alt+S with media loaded sets `showSubtitles` and clears `showEpisodes`; again clears `showSubtitles`.
- With no media, the command is disabled.
- The help list includes "Subtitle timing" with "Ctrl+Alt+S".
- The menus contain the item.
- `LinuxEnvironment.capabilities.transcriptExtraction` is true, and the other capabilities are unchanged.
- Adding a subtitle file (`addSubtitle`, Ctrl+Shift+O) opens the panel and closes the episode sidebar, as on macOS.
- The stop helper ends a child running `sleep 30` that was started from a `DispatchQueue`, within 2 seconds, on Linux.
- The existing `HistoryStillTests` cancellation test still passes, and still returns quickly.

**Verification:** command, menus and capability tests pass.

### U2. The subtitle timing panel

**Goal:** a GTK panel that shows the transcript and drives matching, drift, timing and export through the model.

**Requirements:** R3, R4, R6, R7, R8, R9, R10, R11; KTD1, KTD3, KTD4.

**Dependencies:** U1.

**Files:**
- `Sources/PlayerGTK/SubtitleTimingPanel.swift` (new; widget plus a `SubtitleTimingText` enum)
- `Tests/PlayerGTKTests/SubtitleTimingPanelTests.swift` (new)

**Approach:**
1. Sections top to bottom as in macOS: status, search entry bound to `search`, transcript list from `transcriptRows` with a Now marker on `currentCueID` and selection bound to `selectedCueID`, and a Follow playback toggle.
2. Then the match buttons ("Match to <time>", "Match second point to fix drift", enabled when `hasFirstAnchor`), the subtitle offset with −0.1s / +0.1s and reset, and audio timing with reset.
3. Last, "Export synced subtitles…" offering Synced SRT, plus Synced ASS/SSA when `canExportStyledSubtitles`, and showing "Exporting…" while `exportingSubtitles`.
4. Keep the visible text in `SubtitleTimingText` functions taking plain values, such as the offset label from `sync` and the match label from the position.

**Execution note:** write the `SubtitleTimingText` tests and the model-level tests first; the widget itself is checked manually.

**Patterns to follow:** `EpisodeSidebar.swift` (sidebar widget, `ObservationBridge`, search entry, list); `SettingsText` tests.

**Test scenarios:**
- Text: the match label for position 754.5 reads "Match to 12:34", built with the shared `clockTime` as on macOS.
- Text: offset labels for 0, +1.25 and −0.1 match macOS formatting, and drift text appears only when the rate is not 1.
- Covers AE1. Model through the panel's calls, with a fake engine and a real external SRT: select a cue, `matchSelected()` at a position 2 s later, and `sync.offset` becomes +2. Reopening the file restores the offset.
- Covers AE2. Two matches at an early and a late cue produce a rate other than 1 that maps both points.
- Covers AE3. With no parsable text, `transcriptStatus` is the "No readable text…" message and `nudge(0.1)` still changes the offset.
- Covers AE4. `exportSubtitles()` with a picker stub returning a temporary URL writes shifted SRT there and leaves the source file byte-for-byte unchanged.

**Verification:** the new tests pass; a manual run shows the panel working on a real SRT.

### U3. Place the panel beside the video

**Goal:** the panel appears on the right of the player, exclusive with the episode sidebar, and works in fullscreen.

**Requirements:** R1, R2; KTD2.

**Dependencies:** U2.

**Files:**
- `Sources/PlayerGTK/MainWindow.swift` (wrap the episode widget in the end-side split view; keep controls up while open)
- `docs/guide.md` (Linux section: a Subtitle timing paragraph and the shortcut; remove subtitle timing from the macOS-only list)

**Approach:**
1. In `buildPlayerPage`, wrap `episodes.widget` in the new split view holding the panel, and put that in the stack the GLES fix introduced, or in the toolbar content on `main` (see the base note below).
2. In `hideIdleControls`, add `model?.showSubtitles == true` to the existing condition that calls `revealControls()`, so the hide timer keeps running and the controls hide again once the panel closes.
3. Update the guide, including that adding a subtitle file opens the panel, as on macOS.

**Patterns to follow:** how `EpisodeSidebar` wraps `overlay`; the fullscreen notes in `MainWindow`.

**Test scenarios:** Test expectation: none for layout; the `showSubtitles`/`showEpisodes` exclusivity is shared-model behavior already covered by U1's command test. Manual: AE5 in GNOME.

**Verification:** the manual check passes; the existing Linux suite and graphics check still pass.

**Base note:** if PR #32 has merged when this starts, the player page has the error-page `GtkStack`; wrap the episode widget inside its player child. Otherwise build on `main` as it is.

---

## Verification Contract

| Check | Command or action | Proves |
|---|---|---|
| Linux tests | `player-ci:noble` with the `player-build` volume, `scripts/build-linux.sh debug`, `scripts/test-linux.sh` (plus `scripts/test-linux-graphics.sh` when present on the base) | R1, R3–R11 logic, AE1–AE4 |
| Manual (owner, GNOME) | Open an episode with an external SRT and an MKV with an embedded track. Ctrl+Alt+S, search, Match, drift, nudge, reset, export, and fullscreen with the panel open | R1–R4, R9, R10 look and feel, AE5 |
| macOS | CI on the shared PR | macOS unchanged (no shared-model edits) |

---

## Definition of Done

- R1–R11 are met, and AE1–AE5 hold.
- The Linux suite passes in the image, and part A is committed on the feature branch, awaiting part B before the PR opens.
- `docs/guide.md` documents subtitle timing on Linux.
- No experimental or abandoned code from approaches that did not pan out remains in the diff.
