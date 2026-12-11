---
title: Linux Episodes and History - Plan
type: feat
date: 2026-12-11
topic: linux-episodes-history
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Linux Episodes and History - Plan

## Goal Capsule

- **Objective:** On Linux, finding the next episode and picking a show back up work the way they do on macOS. While a file plays, the episodes in its folder are one keystroke away with their progress. The home screen shows each folder as a card with a frame from the video, and it can be searched and pruned. This plan covers only the episodes and history area of the Linux follow-up work. Settings, subtitle tooling, intro skip, TVmaze, OpenSubtitles, clip export and Picture in Picture are not active scope.
- **Means:** GTK/libadwaita surfaces over the episode and history behavior `PlayerModel` already has (KTD4, KTD5), plus ffmpeg shipped in the AppImage for the card frames (KTD1–KTD3).
- **Product authority:** the repository owner, who is also the only user. Layout and behavior follow the macOS app unless a requirement below says otherwise. The Product Contract outranks the Planning Contract, and both outrank unit text.
- **Branch and delivery:** one pull request from a new branch created from `feat/linux-gnome-integration`, not from `main`. The PR targets `main` if the GNOME integration PR has merged by then, otherwise `feat/linux-gnome-integration`.
- **Stop conditions:** stop and ask if a change would alter macOS behavior beyond the extractions in U1 and U2. Also stop if a needed GTK or libadwaita API is missing on Ubuntu 24.04 (GTK 4.14, libadwaita 1.5), or if the AppImage cannot run its bundled ffmpeg on a system without ffmpeg installed.
- **Finishes and ships:** the implementing agent builds, tests and opens the PR. The owner runs the manual GNOME checks in the Verification Contract and merges.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: changed: added R20–R22, macOS parity details that research found in `Sources/Player/HistoryView.swift` and the owner confirmed before planning; R11's button label now reads "Continue Watching", the macOS wording. Nothing else changed.

### Summary

The Linux app gains the macOS episode sidebar and the macOS card-based history, laid out as on the Mac. Folder cards show a local video frame produced by ffmpeg, which the AppImage now bundles.

### Problem Frame

The Linux history is a plain text list grouped by folder, with no search and no way to remove anything. While a file plays there is no view of the rest of its folder, so moving to a specific episode means opening files by hand. The macOS app solved both with the episode sidebar and history cards. The shared model already carries the logic, so only the Linux surfaces are missing.

### Key Decisions

- **Match the macOS layout and behavior as closely as GTK/libadwaita allows.** The owner chose parity over a GNOME-specific redesign. Governs R1–R16, R20–R22. (session-settled: user-directed — chosen over sketching alternative layouts: the macOS look is the reference.)
- **Cards show a video frame.** Governs R9, R10. (session-settled: user-directed — chosen over a text-only history: closer to macOS, accepting new frame-extraction work.)
- **Frames come from ffmpeg bundled in the AppImage, used as on macOS.** Also prepares later features that need ffmpeg (intro skip, clip export, embedded-subtitle transcripts). Governs R9, R17, R18. (session-settled: user-directed — chosen over a hidden mpv instance and over capturing the last frame on close: same behavior as macOS and reusable later, accepting a larger AppImage.)
- **Clearing all history asks no confirmation, as on macOS.** Clearing keeps media files and saved progress, so nothing is lost but the recent list. Governs R14.

### Requirements

**Episode sidebar**

- R1. A sidebar on the left of the player lists the playable files in the current file's folder in natural filename order. It opens and closes with Ctrl+E, with a button beside the playback controls, and from the main menu.
- R2. Each row shows the file's title, its saved progress or watched state, and highlights the episode that is playing.
- R3. Activating a row opens that file at its saved position; a finished episode plays again from the start, and activating the current episode keeps its position.
- R4. The sidebar has a search field with the same word matching as history search, a refresh action that re-reads the folder, a "Current episode" action that clears the search and scrolls to the playing row, a file count, and a close button.
- R5. The sidebar stays open while moving between episodes and in fullscreen.
- R6. Progress loads in the background from playback records, including for files not in recent history, and a folder that cannot be read shows an error in the sidebar.

**History**

- R7. The home screen has a "History" heading with the file count (or "N of M files" while searching), a clear-all button, and a search field.
- R8. History search matches titles and folder names with all words in any order, partial words allowed, and punctuation, accents and capitalization ignored; clearing it restores the full list.
- R9. Each folder is a card with a frame from its last-played file, taken at the saved position, or at 30% of the duration when that file is finished. Without a frame the card shows a placeholder icon.
- R10. A card shows the show name and last-played episode taken from the filename, the folder path, the position and duration, the bookmark count, and either "N% watched" or "Finished".
- R11. A card has a primary button that reads "Continue Watching" (resume the last-played file) or "Play Next File" once that file is finished, and a "See Files" / "Hide Files" toggle.
- R12. "See Files" lists every playable file directly in the folder in natural order, including unplayed files and files with saved progress outside recent history, plus history entries whose file is missing. Each row shows its state and opens the file.
- R13. While searching, each card lists its matching history entries without being expanded.
- R14. The user can remove a folder from history with a button on its card, remove one file's entry or reveal it in Files from that file's row menu, and clear the whole history with the clear-all button. None of these deletes media or saved progress.
- R15. Clicking a card's folder path opens that folder in Files.
- R16. Ctrl+Shift+H still saves the position, stops playback and returns to this screen.
- R20. A card shows when its last-played file was last played: "Today", "Yesterday", or the date.
- R21. A file's row menu has "Open at Bookmark" listing that file's bookmarks when it has any; choosing one opens the file at that bookmark.
- R22. A search with no matches shows "No matching files" with a "Clear search" button.

**Packaging and docs**

- R17. The Linux AppImage bundles ffmpeg, and the app finds it there before looking on the system path.
- R18. A source build without ffmpeg runs normally and shows placeholder icons instead of frames.
- R19. The Linux sections of `README.md` and `docs/guide.md` describe the episode sidebar and history, and fix the stale shortcuts (Alt+← and plain ←/→ seeking).

### Acceptance Examples

- AE1. **Covers R3.** Given episode 4 is playing at 12:00 and episode 2 is finished, when the user activates episode 2 it plays from 0:00; when the user activates episode 4 playback stays at 12:00.
- AE2. **Covers R9.** Given a folder whose last-played file stopped at 18:30 of 42:00, its card shows the frame at 18:30; once that file is finished, the card shows the frame at 12:36.
- AE3. **Covers R11, R12.** Given a folder of 10 episodes where only episode 3 was played and finished, the card reads "Play Next File" and opens episode 4; "See Files" lists all 10 files with episode 3 marked finished.
- AE4. **Covers R14.** Given a card's folder, when the user clears all history and later reopens a file from that folder, the file resumes at its saved position.
- AE5. **Covers R18.** Given a source build on a system without ffmpeg, the history shows every card with the placeholder icon and all actions work.

### Scope Boundaries

- TVmaze on the cards and in ordering: posters, episode stills, titles and summaries, season progress, missing episodes, series details, "Choose Show on TVmaze…" and TVmaze episode order. Order is natural filename order.
- Bundling ffprobe and fpcalc; they arrive with the features that need them.
- Settings for history or episodes, since Linux has no Settings window yet.
- Subtitle timing panel. On macOS it shares the side space with the episode sidebar; when it reaches Linux, opening one closes the other.
- Persisting card frames to disk; as on macOS they live in memory for the session.
- Themes and the macOS controller layout options for the sidebar button.
- Not built: a confirmation or undo for clear-all (see Key Decisions); evidence that users lose a list they wanted would change this.
- Not built: a static ffmpeg build downloaded at packaging time (KTD3).

### Dependencies / Assumptions

- The shared `PlayerModel` already provides the folder episode list, background record loading, episode search, history grouping and search, continue/next, history removal and folder reveal; this work does not change that behavior.
- Ubuntu 24.04's `ffmpeg` package, bundled with its libraries, keeps the AppImage within its supported baseline (x86_64, Ubuntu 24.04 / Fedora 40 and later).

### Sources / Research

- `Sources/Player/EpisodeSidebar.swift`: macOS sidebar layout and actions; width 281, leading side.
- `Sources/Player/HistoryView.swift`: macOS cards, folder file listing (`HistoryFolderFile.load`), row states, file menu and removal actions.
- `Sources/Player/TimelinePreview.swift`: `historyStill` and `decode`, the ffmpeg frame extraction, its timeout, cancellation and in-memory cache.
- `Sources/PlayerCore/ExternalTool.swift`: tool lookup, currently macOS paths only.
- `Sources/PlayerPresentation/PlayerModel.swift`: `showEpisodes`, `refreshEpisodes`, `episodes(matching:)`, `openEpisode`, `continueWatching`, `removeHistory`, `removeHistoryFolder`, `clearHistory`, `revealFolder`, `open(_:at:)`.
- `Sources/PlayerGTK/HistoryPage.swift`, `Sources/PlayerGTK/MainWindow.swift`: the current Linux history list and player page.
- `docs/plans/2026-12-10-1108-feat-linux-gnome-integration-plan.md`: the command catalog that new shortcuts and menu entries join.
- `docs/plans/2026-12-07-1416-feat-linux-port-plan.md`: the decision to defer bundling ffmpeg until a Linux feature needed it.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **The ffmpeg frame extraction moves to `PlayerCore` and returns JPEG bytes; each platform turns the bytes into its own image.** The arguments, the 4 s timeout, the temp-file output, cancellation, the serial queue and the cache key in `TimelinePreview.swift` are plain Foundation; only `NSImage` ties them to AppKit. The shared extractor caches bytes in memory (32 entries, about 12 MB, as today). macOS wraps the bytes in `NSImage`, and Linux in a `GdkTexture`. The sample-time rule (saved position, or 30% of the duration when finished) moves with it. A headless-mpv extractor already exists in `Sources/PlayerGTK/CoverArt.swift`; it stays for the MPRIS cover and is not used for cards, per the settled ffmpeg decision. Instantiates R9, R18.
- KTD2. **On Linux, `ExternalTool` looks beside the running executable first, then in `/usr/bin` and `/usr/local/bin`.** linuxdeploy installs extra executables next to `Player` in the AppDir's `usr/bin`, so a lookup beside the executable finds the bundled ffmpeg without depending on `$APPDIR`. The macOS order does not change. `SubtitleFileExport` would also find ffmpeg on Linux, but nothing on Linux calls it yet, so it needs no capability gate in this work. Instantiates R17, R18.
- KTD3. **The AppImage bundles Ubuntu 24.04's `ffmpeg` binary through linuxdeploy as a second executable, with its license text.** linuxdeploy walks and bundles its libraries the same way it does for `Player`. libmpv already pulls in the same distribution's libav* libraries, so there is one copy of each. The Debian copyright file goes into the AppDir. The PR reports how much the AppImage grows. A static ffmpeg downloaded at packaging time was not chosen: it adds an unpinned external binary to the release. Instantiates R17. (session-settled: user-approved — chosen over a static ffmpeg build: avoids an external binary in the release; the size growth is reported, not capped.)
- KTD4. **The sidebar is an `AdwOverlaySplitView` (libadwaita 1.4) wrapping the player page's overlay.** The sidebar is on the start side, about 281 px wide, and never collapses into an overlay. Its `show-sidebar` follows `model.showEpisodes`. Because it wraps the overlay rather than sitting inside the vertical box, fullscreen's re-parenting of the controls does not touch it (R5). A file mpv cannot play shows the existing "Could not play this file" toast and the sidebar stays open. The GL render-failure status page keeps replacing the toolbar content as today. Instantiates R1, R5.
- KTD5. **The history page rebuilds from the model as it does today, and keeps its own state across rebuilds.** The page remembers the search text and the set of expanded folders, and clears the expanded set when the search text changes, as macOS does. The heading, search entry and clear-all button are built once and are not part of the rebuilt region, so typing keeps focus; only the card list rebuilds. Card frames load through KTD1 after each rebuild, and a frame already decoded for the same file and time is shown at once instead of the placeholder. A generation counter discards results that arrive after a newer rebuild. Instantiates R7–R13, R20–R22.
- KTD6. **Only APIs available in GTK 4.14 and libadwaita 1.5 are used.** The development machine has newer headers, so `AdwSpinner` (1.6) and `AdwWrapBox` (1.7) would compile locally and fail on Ubuntu 24.04. Use `GtkSpinner`, `GtkFlowBox` or plain boxes instead. `GtkPicture`, `GtkSearchEntry` and `gdk_texture_new_from_bytes` are within the baseline.
- KTD7. **The folder-file loader for "See Files" moves to `PlayerCore` and takes the record store from the platform storage.** The macOS loader builds a default `RecordStore()`, which on macOS points at the same directory as `environment.storage`. Passing the storage paths keeps macOS unchanged and gives Linux its XDG location. Instantiates R12.
- KTD8. **Row state and labels are pure functions in `PlayerGTK`, tested without a display.** They cover episode rows, history file rows and card text: the state icon, the progress or "Watched"/"Finished" label, "N% watched", "Last played", the date title and the bookmark count. The GTK widgets only render them. Instantiates R2, R10, R12, R20.

### High-Level Technical Design

Card frame pipeline:

```mermaid
flowchart LR
  E[PlaybackHistoryEntry] --> T[sample time rule]
  T --> X[shared extractor in PlayerCore]
  L[ExternalTool lookup] --> X
  X -->|ffmpeg to temp JPEG| B[JPEG bytes + in-memory cache]
  B --> M[macOS: NSImage]
  B --> G[Linux: GdkTexture in GtkPicture]
  X -->|no ffmpeg / timeout / failure| P[placeholder icon]
```

Player page after this work:

```mermaid
flowchart TD
  TV[AdwToolbarView] --> SV[AdwOverlaySplitView]
  SV --> SB[Episode sidebar]
  SV --> C[content]
  C --> OV[GtkOverlay]
  OV --> VB[video box: up-next bar, video, controls]
  OV --> IND[indicator overlay]
  OV --> CR[fullscreen controls revealer]
```

### Assumptions

- linuxdeploy bundles a second `--executable` and its library closure the same way it bundles `Player`, and the result runs on a system without ffmpeg.
- `HUDVisibility` animation is not needed on Linux; the split view's own reveal animation stands in for it.

### Deferred to Implementation

- The exact AppImage size growth, reported in the PR.
- Helper names for the new widgets (search entry, picture, list rows) in `Sources/PlayerGTK/GTK/Widgets.swift`.
- Whether the history card list uses `GtkListBox` rows or plain boxes, chosen by what renders the macOS card closest within KTD6.

### Risks

- **AppImage size.** Ubuntu's `ffmpeg` links about 190 libraries on the development machine, many of them shared with libmpv. Mitigation: report the size; revisit a trimmed build if it is unacceptable.
- **Tests that forbid the feature today.** `Tests/PlayerGTKTests/PlayerCommandsTests.swift` requires that no command mentions "episode" and that Ctrl+E stays unbound, and its shortcuts-dialog test hides "Episode" rows. `Tests/PlayerGTKTests/PlayerMenusTests.swift` pins section contents and indexes sections by position. These change deliberately in U4.

---

## Implementation Units

### U1. Shared history frame extraction and Linux tool lookup

- **Goal:** one ffmpeg frame extractor shared by macOS and Linux, and a Linux lookup that finds ffmpeg beside the executable or on the system path.
- **Requirements:** R9, R17, R18; KTD1, KTD2.
- **Dependencies:** none.
- **Files:**
  - Create `Sources/PlayerCore/HistoryStill.swift` (extractor, sample-time rule, byte cache).
  - Modify `Sources/PlayerCore/ExternalTool.swift`.
  - Modify `Sources/Player/TimelinePreview.swift` (`historyStill` delegates to the shared extractor and wraps `NSImage`).
  - Modify `Sources/Player/HistoryView.swift` (sample time from the shared rule).
  - Test `Tests/PlayerCoreTests/HistoryStillTests.swift`, `Tests/PlayerCoreTests/ExternalToolTests.swift`.
- **Approach:**
  1. Move the ffmpeg arguments, temp-JPEG output, 4 s timeout, cancellation and serial queue out of `TimelinePreviewProvider` into the shared extractor, returning bytes.
  2. Key the cache as today (path, modification date, size, stream, floored time).
  3. Add a Linux branch to `ExternalTool.path` per KTD2; macOS order unchanged.
  4. macOS `historyStill` keeps its signature and behavior.
- **Patterns to follow:** `Sources/Player/TimelinePreview.swift` `decode` and `historyStill`; `Sources/PlayerCore/ClipExport.swift` for `Process` use in `PlayerCore`.
- **Test scenarios:**
  - Covers AE2. Sample time for an entry at 18:30 of 42:00, unfinished, is 1110 s; for the same entry finished it is 756 s.
  - Sample time for an entry at 0.5 s of 600 s uses 30% of the duration (position not past 1 s).
  - With ffmpeg available (test enabled only when `/usr/bin/ffmpeg` exists, as `CoverArtTests` does), extracting from a generated 3 s fixture video returns non-empty JPEG bytes.
  - A second request for the same file and time returns cached bytes without running ffmpeg again.
  - An unreadable path returns nil without launching ffmpeg.
  - Cancelling an in-flight extraction returns nil and leaves no temp file.
  - Covers AE5. With the lookup pointed at an empty directory and no system ffmpeg, the extractor returns nil.
  - On Linux, a tool placed beside the executable directory wins over `/usr/bin`.
- **Verification:** macOS history cards still show frames (CI macOS build and tests pass); Linux tests pass with and without ffmpeg installed.

### U2. Shared folder-file listing for "See Files"

- **Goal:** the "See Files" loader lives in `PlayerCore` and reads records from the platform storage.
- **Requirements:** R12; KTD7.
- **Dependencies:** none.
- **Files:**
  - Create `Sources/PlayerCore/HistoryFolderFiles.swift`.
  - Modify `Sources/Player/HistoryView.swift` (use the shared loader with `environment.storage`).
  - Test `Tests/PlayerCoreTests/HistoryFolderFilesTests.swift`.
- **Approach:** move `HistoryFolderFile.load(beside:)` and the "missing history entries" merge into `PlayerCore`, taking the record directory and attribute name as inputs.
- **Patterns to follow:** `PlayerModel.refreshEpisodes` store construction; `Tests/PlayerCoreTests/FolderQueueTests.swift` temp-directory fixtures.
- **Test scenarios:**
  - Covers AE3. A folder with 10 media files where episode 3 has a finished record lists 10 files in natural order with episode 3's record attached.
  - A history entry whose file was deleted appears after the folder files, with no record.
  - Hidden files and non-media extensions are excluded.
  - An unreadable folder throws, and the caller's message reads "Could not read this folder: …".
- **Verification:** macOS "See Files" behaves as before; the shared tests pass on Linux.

### U3. Episode sidebar on Linux

- **Goal:** the macOS episode sidebar on Linux, toggled by Ctrl+E, a controls button and the main menu.
- **Requirements:** R1–R6; KTD4, KTD6, KTD8.
- **Dependencies:** none.
- **Files:**
  - Create `Sources/PlayerGTK/EpisodeSidebar.swift`.
  - Modify `Sources/PlayerGTK/MainWindow.swift` (split view around the overlay).
  - Modify `Sources/PlayerGTK/ControlsBar.swift` (sidebar button first in the bar; include its state in `menuOpen` only if it opens a popover).
  - Modify `Sources/PlayerGTK/GTK/Widgets.swift` (search entry and list helpers).
  - Create `Sources/PlayerGTK/HistoryLabels.swift` with the episode-row state (KTD8); U5 adds the history labels to it.
  - Test `Tests/PlayerGTKTests/HistoryLabelsTests.swift`.
- **Approach:**
  1. Header row: "Episodes", refresh, close. Folder name caption, search entry, scrolling list, footer with file count, loading spinner and "Current episode".
  2. Rows from `model.episodes(matching:)`; state from `episodeRecords`, and from live `position`/`duration` for the playing row. A search with no matches shows "No matching episodes" in the list area, as on macOS.
  3. Activation calls `model.openEpisode`; "Current episode" clears the search and scrolls to the playing row.
  4. Bind `model.showEpisodes`, `episodeRecords`, `episodesLoading`, `episodesError` and `media` through `ObservationBridge`.
  5. Rebuild rows on media change so the highlight follows the playing file while the sidebar stays open (R5).
- **Patterns to follow:** `Sources/Player/EpisodeSidebar.swift` for content and order; `Sources/PlayerGTK/HistoryPage.swift` for binding and the destroy guard; `Sources/PlayerGTK/TimelineBookmarks.swift` for widget-local actions.
- **Test scenarios:**
  - Row state for a finished record is "Watched"; for a record at 12:00 of 40:00 it shows that position and duration; for no record it shows no progress.
  - The playing row's state uses the live position, not the saved record.
  - Covers AE1. Opening a finished episode resumes at 0 and opening the current episode leaves the position unchanged (through `PlayerModel` with `FakePlaybackEngine`).
  - The file-count footer reads "1 file" and "10 files".
  - A search matching no file yields the "No matching episodes" state.
- **Verification:** on GNOME, Ctrl+E, the controls button and the menu each toggle the sidebar; it stays open across N/P navigation and in fullscreen; opening a file mpv cannot play shows the toast while the sidebar stays open and usable.

### U4. Command, menu and shortcuts for episodes

- **Goal:** the "Episodes" command joins the Linux catalog, menus and shortcuts dialog, and the tests that forbade it change.
- **Requirements:** R1, R16; KTD4.
- **Dependencies:** U3.
- **Files:**
  - Modify `Sources/PlayerGTK/PlayerCommands.swift` (entry `episodes`, Ctrl+E, files group, help row; available while media is loaded).
  - Modify `Sources/PlayerGTK/PlayerMenus.swift`.
  - Modify `Tests/PlayerGTKTests/PlayerCommandsTests.swift`, `Tests/PlayerGTKTests/PlayerMenusTests.swift`.
- **Approach:** add the command beside "Playback History" in the files group. Remove "episode" and Ctrl+E from the forbidden lists; keep the rest of the deferred-feature checks. Update the shortcut table, the row counts and the section expectations.
- **Patterns to follow:** existing `history` entry; the `CommandWindow` protocol and the tests' `RecordingWindow` if the toggle needs a window hook.
- **Test scenarios:**
  - Ctrl+E maps to exactly the `episodes` command, and no key is bound twice.
  - The command is unavailable with no media loaded and activating it then changes nothing.
  - Activating it with media loaded flips `model.showEpisodes`.
  - The shortcuts dialog lists "Episodes" in the Files group.
  - The main menu's files section lists `episodes` after `history`.
  - Ctrl+Shift+H still returns to history and closes the sidebar (`showHistory` resets `showEpisodes`).
- **Verification:** all PlayerGTK tests pass with the updated invariants.

### U5. Card-based history page on Linux

- **Goal:** the macOS history page on Linux: heading, search, cards with frames, See Files, menus and removal.
- **Requirements:** R7–R16, R20–R22; KTD1, KTD5, KTD6, KTD7, KTD8.
- **Dependencies:** U1, U2, U3.
- **Files:**
  - Modify `Sources/PlayerGTK/HistoryPage.swift` (page, heading, search, empty states).
  - Create `Sources/PlayerGTK/HistoryCard.swift` (card, file rows, row menu, frame loading).
  - Modify `Sources/PlayerGTK/HistoryLabels.swift` (add the card and file-row labels, KTD8).
  - Modify `Sources/PlayerGTK/GTK/Widgets.swift` (picture from bytes).
  - Test `Tests/PlayerGTKTests/HistoryLabelsTests.swift`.
- **Approach:**
  1. Heading "History" with the count and a clear-all button calling `model.clearHistory()`; search entry focused when the page appears.
  2. Cards from `PlaybackHistoryFolder.groups(in:query:)`. Frame on the left via U1 in a cover-fit `GtkPicture`, placeholder icon otherwise. Show and episode from `cardTitle`, date, remove-folder button, folder path button calling `model.revealFolder` (toast on failure), progress bar, "N% watched" or "Finished".
  3. "Continue Watching"/"Play Next File" calls `model.continueWatching`; "See Files"/"Hide Files" loads U2's list off the main thread. While it loads, the expanded card shows a `GtkSpinner` row; on a read failure it shows "Could not read this folder: …" in place of the rows. A load that finishes after the card collapses or the page rebuilds is discarded.
  4. File rows: state icon, title via `fileTitle(_:inShow:)`, "Last played", bookmark count, progress, opening the file. Unavailable files are insensitive.
  5. Row menu: "Open at Bookmark" submenu calling `model.open(_:at:)`, "Show in Files", "Remove from History".
  6. Search with no matches shows "No matching files" and "Clear search"; an empty history keeps today's status page.
- **Patterns to follow:** `Sources/Player/HistoryView.swift` for content and order; `Sources/PlayerGTK/TimelineBookmarks.swift` for the per-row menu action group; `Sources/PlayerGTK/CoverArt.swift` for background work delivered through the scheduler.
- **Test scenarios:**
  - Heading count reads "12 files", and "3 of 12 files" while searching.
  - A card for an unfinished entry at 50% reads "50% watched"; for a finished one, "Finished", and the primary button reads "Play Next File".
  - The date title is "Today" for now, "Yesterday" for 24 h earlier, and a long date otherwise.
  - A file row for a file with no record and no history entry reads "Play" with no progress; a finished one reads "Watched".
  - A history entry whose file is missing renders as "Unavailable".
  - A row with two bookmarks yields an "Open at Bookmark" list of two times in order.
  - Covers AE4. Clearing history and reopening a file from that folder resumes at its saved position (through `PlayerModel`).
- **Verification:** on GNOME, the history matches the macOS screenshot's structure; frames appear with ffmpeg present and placeholders without it; every removal action leaves media and progress intact.

### U6. Bundle ffmpeg in the AppImage and update the docs

- **Goal:** release AppImages carry a working ffmpeg with its license, and the Linux docs describe the new features.
- **Requirements:** R17, R19; KTD2, KTD3.
- **Dependencies:** U1.
- **Files:**
  - Modify `scripts/package-appimage.sh` (second `--executable`, license copy, smoke check).
  - Modify `.github/workflows/release.yml` (install `ffmpeg` in the `linux-appimage` job).
  - Modify `README.md`, `docs/guide.md` (Linux sections).
- **Approach:**
  1. Pass `/usr/bin/ffmpeg` to linuxdeploy alongside `Player`.
  2. Copy `/usr/share/doc/ffmpeg/copyright` into the AppDir.
  3. After packaging, run the bundled `usr/bin/ffmpeg -version` from the AppDir, as the script already smoke-tests `--version`.
  4. Rewrite the Linux guide section to the current shortcuts and add the episode sidebar and history.
- **Execution note:** this is packaging; prove it with the packaging smoke check and a run on a system without ffmpeg, not with unit tests.
- **Patterns to follow:** the existing linuxdeploy call and smoke step in `scripts/package-appimage.sh`; `scripts/bundle-dependencies.py` license copying on macOS.
- **Test expectation:** none -- packaging and docs; verified by the smoke check and manual run below.
- **Verification:** the release job builds the AppImage; its bundled ffmpeg runs; on a machine or container without ffmpeg the AppImage shows history frames; the PR states the size growth.

---

## Verification Contract

| Check | Command or action | Proves |
|---|---|---|
| Linux build | `scripts/build-linux.sh` | Builds against the system GTK/libadwaita |
| Linux tests | `scripts/test-linux.sh` | U1–U5 unit tests and updated catalog invariants |
| macOS build and tests | CI `ci.yml` macOS jobs (`scripts/test.sh`) | macOS unchanged after U1, U2 |
| Baseline | CI `build_linux` job in the `swift:6.2-noble` container | No API above GTK 4.14 / libadwaita 1.5 (KTD6) |
| AppImage | `scripts/package-appimage.sh` | ffmpeg bundled and runnable (U6) |
| Manual GNOME | Run the AppImage on Ubuntu GNOME, with and without system ffmpeg | R1–R6 sidebar behavior, R7–R16 and R20–R22 history, AE1–AE5 |

---

## Definition of Done

- Every requirement R1–R22 is met, and AE1–AE5 hold.
- Linux and macOS CI pass; the AppImage job packages ffmpeg and its smoke check passes.
- The manual GNOME checks pass on the owner's machine.
- macOS history frames and "See Files" behave as before.
- The PR description states the AppImage size before and after.
- No experimental or abandoned code from approaches that did not pan out remains in the diff.

---

## Deferred / Open Questions

These entries are review items left for the author. They do not block implementation.

### From 2026-12-11 review

- **The card frame rule in R9 leaves out the 1-second threshold the U1 tests expect** — R9 (card frame sample time) and U1 (P2, coherence, confidence 75)

  Read literally, R9 samples an unfinished file at its saved position even when that position is 0.5 s. macOS uses the saved position only when it is past 1 s, and the U1 test expects 30% of the duration in that case. The Product Contract and its test disagree.

  Change: amend R9 so the frame is taken at the saved position when it is past 1 s and the file is unfinished, and otherwise at 30% of the duration, as on macOS.
