---
title: Linux GNOME Integration - Plan
type: feat
date: 2026-12-10
topic: linux-gnome-integration
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Linux GNOME Integration - Plan

## Goal Capsule

- **Objective:** On Ubuntu GNOME, Player is controlled the way it is on macOS. Media keys, headsets and the GNOME panel drive it. The macOS keyboard shortcuts work. Bookmarks can be made and used. Every command the Mac exposes through its menu bar is reachable. This plan covers only the GNOME integration area of the Linux follow-up work. Episodes, subtitles tooling and video tools are not active scope.
- **Means:** Linux surfaces and two Linux services (MPRIS, file manager) are built over behavior the shared player model already has. A Linux command catalog drives keys, menus and help (KTD3), and the GDBus-based MPRIS adapter reads a now-playing session shared with macOS (KTD1, KTD5).
- **Product authority:** the repository owner, who is also the only user. Behavior follows the macOS app unless a requirement below says otherwise. The Product Contract outranks the Planning Contract, and both outrank unit text.
- **Execution profile:** one pull request against `main`, units landed in the order below.
- **Stop conditions:** stop and ask if a change would alter macOS behavior beyond the two extractions in U1 and U2. Also stop if a GTK or libadwaita API needed here is missing on Ubuntu 24.04 (GTK 4.14, libadwaita 1.5), the oldest system the AppImage supports.
- **Finishes and ships:** the implementing agent builds, tests and opens the PR. The owner runs the manual GNOME checks in the Verification Contract and merges.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: unchanged in scope. Its two Deferred-to-Planning questions (how the cover image is captured, and the MPRIS identity) are answered in KTD6 and KTD5 and were removed from Outstanding Questions.

### Summary

The Linux app gains:

- a complete MPRIS presence;
- the macOS keyboard shortcuts with Ctrl for ⌘;
- full bookmarks;
- the on-screen action indicator;
- a header-bar main menu and a video context menu carrying the Mac's menu-bar commands;
- a keyboard shortcuts window.

All of it reuses behavior the shared player model already has. It is done once and to macOS parity, so this area does not need revisiting.

### Problem Frame

The Linux port shipped a deliberately minimal player (`docs/plans/2026-12-07-1416-feat-linux-port-plan.md`, Key Decision "Linux v1 is a minimal player"). On the owner's Ubuntu GNOME desktop that shows in three ways.

First, Player does not register with the desktop as a media player. With Player running, the only MPRIS player on the session bus was the web browser, so the keyboard's play/pause key, a Bluetooth headset's button and the GNOME panel's media controls all drive the browser instead of Player.

Second, the Linux window binds about a dozen keys against roughly 35 on macOS. Keys learned on the Mac do nothing on Linux, and two behave differently: the arrows seek 5 s instead of 10 s, and Alt+← opens history instead of the previous chapter.

Third, bookmarks, chapters, jump-to-time and the other menu-bar commands have no Linux surface at all, because GNOME apps have no menu bar and the Linux header bar carries no menu.

The owner had not noticed a keyboard problem because they use the window keys with the window focused. The gap only shows when another app has focus or a Mac-only key is pressed.

### Key Decisions

- **Scope is all four areas, to macOS parity.** The areas are MPRIS, shortcuts, bookmarks and the shortcuts window. Governs R1–R27. (session-settled: user-directed — chosen over a subset of the four areas: "lo más completo posible para no tener que tocarlo a futuro".)
- **Menu-bar commands live in both a header-bar main menu and a right-click menu on the video.** Governs R20–R23. (session-settled: user-approved — chosen over only a main menu, which is hidden in fullscreen, and over only a context menu, which is less discoverable in GNOME.)
- **Shortcuts map ⌘ to Ctrl, the Mac wins conflicts, and GNOME aliases are added.** Governs R9–R13. (session-settled: user-approved — chosen over keeping the current Linux 5 s arrows and Alt+← for history, and over omitting the GNOME aliases.)
- **MPRIS goes beyond macOS.** It adds Raise, remote seek and set-position, and cover art, on top of the macOS command set. Governs R1–R8. (session-settled: user-approved — chosen over exact macOS parity, where clicking the panel entry does nothing, and over parity plus Raise only.)
- **Commands for features Linux does not have yet are left out, not shown disabled.** The features listed under Scope Boundaries › Deferred appear in no shortcut, menu or shortcuts-window entry. Each later area adds its own. Governs R10, R20, R25.
- **Bookmarks stay per platform.** Bookmarks live in the playback record, which the port deliberately keeps separate per OS. Bookmarks made on the Mac therefore do not appear on Linux for the same file, and the reverse. Governs R14.

### Requirements

**Media player integration (MPRIS)**

- R1. While Player is running, it is registered with the session as an MPRIS media player named "Player". It is listed in the GNOME panel's media controls and is reachable by tools such as `playerctl`.
- R2. While a file is loaded, Player publishes:
  - its title (the file name without extension);
  - its duration;
  - its position;
  - its playing or paused state;
  - a cover image taken from the video once when the file opens.
- R3. Play, pause, play/pause, previous and next sent through MPRIS act as the same commands do on macOS. Previous and next move to the adjacent file in the folder. Each is reported unavailable when there is no adjacent file in that direction.
- R4. Seek-by-offset and set-position sent through MPRIS move playback. The new position is announced to listeners.
- R5. Raise from the media controls brings the Player window to the front. Quit closes Player.
- R6. Volume read and set through MPRIS track Player's own volume in both directions.
- R7. When no file is loaded, as on the history screen, Player stays registered and reports stopped. Playback, seek and file navigation are reported unavailable.
- R8. The published state follows every change made in the window, by keyboard or by another MPRIS client. This covers play/pause, seeks, file changes, volume and the end of a file.

**Keyboard shortcuts**

- R9. The Linux app binds every shortcut in the table below. ⌘ on macOS maps to Ctrl, and ⌥ maps to Alt.

  | Action | Keys |
  |---|---|
  | Play / pause | Space, F8 |
  | Seek back / forward 10 s | ← / → |
  | Seek back / forward 5 s | Shift+← / Shift+→ |
  | Volume up / down | ↑ / ↓ |
  | Mute / unmute | M |
  | Jump to time | Ctrl+J |
  | Previous / next frame | , / . |
  | Previous / next chapter | Alt+← / Alt+→ |
  | Open media | Ctrl+O |
  | Playback history | Ctrl+Shift+H |
  | Previous / next file | P / N, F7 / F9 |
  | Show in Files | Ctrl+R |
  | Close window | Ctrl+W |
  | Bookmark current time | B |
  | Bookmark a time | Ctrl+B |
  | Remove nearest bookmark | Shift+B |
  | Previous / next bookmark | Shift+P / Shift+N |
  | Next audio track | A |
  | Next subtitle track / off | S |
  | Open subtitle file | Ctrl+Shift+O |
  | Subtitles earlier / later | [ / ] |
  | Audio earlier / later | Shift+[ / Shift+] |
  | Toggle fullscreen | Ctrl+F, F, F11 |
  | Exit fullscreen | Esc |
  | Keyboard shortcuts | Ctrl+/, Ctrl+?, F1 |
  | Quit | Ctrl+Q |

- R10. No Linux shortcut exists for the macOS-only features listed under Scope Boundaries.
- R11. Alt+← no longer opens history, and the arrows no longer seek 5 s without Shift. Both change to the R9 bindings.
- R12. Plain, Shift and Alt shortcuts are ignored while a text field has focus; Ctrl and function-key shortcuts still work there, so Ctrl+O and F1 work while a search field has focus. The previous/next file keys keep working while the "up next" prompt is showing, as on macOS.
- R13. A shortcut whose action is unavailable does nothing and shows no error. Examples: chapters on a file without chapters, bookmarks before the duration is known.

**Bookmarks**

- R14. Bookmarks on Linux use the shared bookmark behavior and are saved in the Linux playback record. They persist per file across sessions on Linux.
- R15. The timeline shows a marker at each bookmark. Hovering a marker shows the bookmark's time and label in place of the time under the pointer.
- R16. Right-clicking a bookmark marker offers Go to Bookmark, Edit Bookmark… and Remove Bookmark. Right-clicking elsewhere on the timeline offers "Bookmark ‹time›" for the time under the pointer.
- R17. "Bookmark a time…" and "Edit Bookmark…" open a dialog that takes a time (hh:mm:ss, mm:ss or seconds) and an optional label. "Jump to Time…" opens the same dialog without the label.
- R18. Remove All Bookmarks and Restore Removed Bookmarks are available as on macOS. Restore brings back the bookmarks removed since the file was opened.
- R19. History cards show the file's bookmark count when it has bookmarks, as on macOS.

**Menus**

- R20. The header bar has a main menu (☰). It carries every macOS menu-bar command that applies to Linux:
  - Open…, Open Subtitles… and Show in Files;
  - Playback History;
  - Jump to Time…;
  - the bookmark commands and a list of the file's bookmarks;
  - previous/next frame;
  - previous/next chapter and a list of chapters;
  - "When a File Finishes";
  - Keyboard Shortcuts and Quit.
- R21. Right-clicking the video opens a context menu with the same commands. It also works in fullscreen, where the header bar is hidden.
- R22. Menu items are enabled under the same conditions as on macOS. For example, chapter items need chapters, bookmark items need a loaded file with a known duration, and Restore needs removed bookmarks. Each item shows its shortcut where it has one.
- R23. "When a File Finishes" lets the user choose among the same behaviors as macOS. The choice persists and governs the existing "up next" prompt.
- R24. Show in Files opens the system file manager at the file's folder with the file selected.

**Feedback and help**

- R25. A keyboard shortcuts window lists every R9 shortcut grouped as on macOS: Playback, Files, Bookmarks, Audio & subtitles, Window & app. It also carries the note that timing adjustments are 0.1 s. It lists nothing from R10.
- R26. The on-screen indicator the Mac shows appears over the video on Linux, in a window and in fullscreen, for the same actions and with the same text. Examples: volume, seeks, file navigation, track changes, delay changes, bookmark actions, play/pause.
- R27. The indicator shows the same extra details as on macOS where an action provides them, such as a progress level or a chapter or bookmark label.

### Acceptance Examples

- AE1. **Covers R1, R3, R8.** Given Player playing a video while the browser has focus, when the user presses the keyboard's play/pause key, then Player pauses. The GNOME panel shows it as paused.
- AE2. **Covers R5.** Given Player in the background with a video loaded, when the user clicks Player's entry in the GNOME panel's media controls, then the Player window comes to the front.
- AE3. **Covers R3, R7.** Given the last file in its folder is playing, then "next" is unavailable to MPRIS clients. Given the history screen with nothing loaded, then Player is listed as stopped and its controls are unavailable.
- AE4. **Covers R4, R8.** Given a video at 10:00, when `playerctl position 30+` is run, then playback moves to 10:30. Listeners see the new position without waiting for the next poll.
- AE5. **Covers R9, R11.** Given a video at 10:00, when → is pressed, then playback is at 10:10. When Shift+→ is pressed, it is at 10:15. When Alt+← is pressed on a file with chapters, it goes to the previous chapter and history does not open.
- AE6. **Covers R13.** Given a file without chapters, when Alt+→ is pressed, then nothing changes and no error appears.
- AE7. **Covers R14, R15, R16.** Given a video, when the user presses B at 12:30, then a marker appears at 12:30 and the indicator confirms it. After closing and reopening the file on Linux, the marker is still there. Hovering it shows "12:30", and right-clicking it offers Go to, Edit and Remove.
- AE8. **Covers R14.** Given a file bookmarked on the Mac, when it is opened on Linux, then no Mac bookmarks appear.
- AE9. **Covers R18.** Given three bookmarks, when the user removes all, then the markers disappear. Restore Removed Bookmarks brings all three back.
- AE10. **Covers R21.** Given fullscreen playback, when the user right-clicks the video, then the context menu opens with the bookmark and chapter commands.
- AE11. **Covers R12.** Given the jump-to-time dialog has focus, when the user types "b" or a space, then the text goes into the field and no bookmark is added and playback does not toggle.

### Scope Boundaries

**Deferred to their own Linux areas**
- Shortcuts, menu items and shortcuts-window entries for intro/outro skip and dismissal, the episode sidebar, the subtitle timing panel, visual subtitle sync, clip marks and clip export (including Export Clip Between Bookmarks), Picture in Picture, Settings, Find Subtitles Online and Check for Updates.

**Not in this work**
- Sharing bookmarks or playback progress between macOS and Linux for the same file.
- Refreshing the MPRIS cover image during playback.
- MPRIS track lists, playlists, shuffle, loop status and playback rate control.
- Remapping or customizing shortcuts.
- macOS window-menu commands (Minimize, Zoom, Bring All to Front), Hide Player, and the Edit menu, which GNOME and GTK already provide or do not use.

<!-- ce-section: work-relationships -->
### How This Work Fits Together

This plan covers the GNOME integration area of the Linux follow-up to the port. The breakdown below is the current understanding, not a committed roadmap.

- Episodes: episode sidebar, intro/outro skip with audio fingerprinting, TVmaze.
  - Depends on bundling ffmpeg and fpcalc in the AppImage.
  - Shares the shortcut, menu and shortcuts-window surfaces this plan builds, and adds its own entries to them.
- Subtitles: OpenSubtitles, subtitle timing panel, visual sync waveform, transcript.
  - Shares the same surfaces.
  - Can proceed independently of this plan.
- Video tools and appearance: clip export, Picture in Picture, history thumbnails, themes, controller layout.
  - Shares the same surfaces.
  - Still to decide whether the MPRIS cover image and history thumbnails share one capture path.

### Dependencies / Assumptions

- The shared player model already implements the bookmark, chapter, frame, track, delay, folder-navigation, jump-to-time and indicator behavior. It also holds the "When a File Finishes" setting. This work adds Linux surfaces and the MPRIS and file-manager services, not new playback behavior.
- GNOME's media controls and media keys route to MPRIS players. The owner's desktop is Ubuntu 26.04 with GNOME on Wayland.

### Sources / Research

- `docs/plans/2026-12-07-1416-feat-linux-port-plan.md`: Linux v1 scope, the deferred feature list, and the per-platform playback record decision.
- `Sources/Player/MediaRemoteController.swift`: the macOS media-key and now-playing contract.
- `Sources/Player/PlayerApp.swift`: the macOS menu bar and key handling. The menus start around line 195 and the arrows are at lines 351–352.
- `Sources/Player/ShortcutSheet.swift`: the macOS shortcuts window and its grouping.
- `Sources/Player/PlaybackSlider.swift`: the timeline bookmark markers, hover and context menu, around line 305.
- `Sources/Player/JumpToTimeView.swift`: the jump-to-time and bookmark dialog.
- `Sources/PlayerGTK/MainWindow.swift`: the current Linux shortcuts (around line 209) and the bare header bar (line 127).
- `Sources/PlayerPresentation/PlatformEnvironment.swift`: the `FileRevealer` interface. Linux currently uses the no-op revealer.
- `Sources/PlayerCore/RecordStore.swift`: the per-platform record attribute names.
- `Sources/PlayerGTK/ControlsBar.swift`: the GTK timeline, which is a `GtkScale` with a click gesture for scrubbing.
- `Support/linux/app.player.Player.desktop`: the desktop entry the AppImage installs. Its name is the MPRIS `DesktopEntry` value.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **The now-playing state and its command handling move to `PlayerPresentation`, and macOS adopts them.** Today `Sources/Player/MediaRemoteController.swift` decides what is published (title, duration, position, playing/paused/stopped) and how play, pause, toggle, previous and next act. A shared session type takes over that logic. It also exposes seek, set-position and volume, which only MPRIS uses. The macOS controller keeps its MediaPlayer calls and reads the shared session, so both platforms answer media commands the same way. The macOS behavior must not change. Instantiates R2, R3, R7.
- KTD2. **The time-entry rules of the jump-to-time and bookmark dialog move to `PlayerPresentation`, and macOS adopts them.** This covers the prefilled text, validation against the duration, and the "untouched time keeps the exact bookmark time" rule (`JumpToTimeView.entry` and `jump()`). The parser itself already lives in `PlaybackNavigation.time` in `PlayerCore`. Instantiates R17.
- KTD3. **One Linux command catalog drives the keyboard, both menus and the shortcuts window.** Each command entry carries:
  - an id;
  - a title;
  - its group (the R25 groups);
  - its key triggers;
  - its availability check;
  - its action.

  Keys keep going through the existing capture-phase `GtkShortcutController`, which ignores plain, Shift and Alt keys while an editable widget has focus, and every key while a dialog is presented in the window (R12). The handler consumes every trigger it matches, even when the command is unavailable, so the navigation view's own Alt+← never pops the player page (R11, R13). Menu items are `GMenu` entries bound to `GAction`s on the window. They show the shortcut through the menu item's display-only accelerator attribute and never register application accelerators. Registered single-letter accelerators would fire while typing and bypass the typing guard. Instantiates R9–R13, R20–R22, R25.
- KTD4. **Command availability uses the macOS conditions, expressed as model state.** Conditions that are more than a one-line check become read-only `PlayerModel` properties so both platforms can use them. Examples are "bookmarks need a loaded file with a known duration" and "chapters need chapters". The catalog only reads these properties. macOS keeps its own menu validation in this work. Instantiates R13, R22.
- KTD5. **MPRIS is a GDBus object exported from the GTK app on the session bus.** It uses GIO's `g_bus_own_name` and `g_dbus_connection_register_object` with introspection XML for `org.mpris.MediaPlayer2` and `org.mpris.MediaPlayer2.Player`. The bus name is `org.mpris.MediaPlayer2.app.player.Player`, Identity is `Player`, and DesktopEntry is `app.player.Player`, which matches `Support/linux/app.player.Player.desktop` so GNOME shows the app's icon. Changes are announced with `PropertiesChanged`, and seeks with `Seeked`. Position is read on demand and never announced, as the specification requires. Rate is fixed at 1.0. Shuffle, LoopStatus and the TrackList interface are not implemented. GIO ships with GTK, so no new dependency is needed. Instantiates R1–R8.
- KTD6. **The MPRIS cover image is a screenshot taken by the playing mpv instance.** It is written as a JPEG under the XDG cache directory, in `Player/Covers`, and published as a `file://` art URL. When the file resumes past the start, the capture happens once the first frame at the resume position is shown. When it starts at 0:00, the capture happens after a few seconds of playback, to avoid a black first frame. A failed capture publishes no art URL. Bundling ffmpeg was not chosen because it would grow the AppImage, which the port plan defers until a feature needs it. Instantiates R2.
- KTD7. **"Show in Files" uses `GtkFileLauncher`'s open-containing-folder call through a Linux `FileRevealer`.** That call goes through the FileManager1 D-Bus interface or the portal and selects the file. The revealer replaces the no-op revealer in `LinuxEnvironment.make`. Instantiates R24.
- KTD8. **The dialogs are libadwaita dialogs available in 1.5.** The time dialog is an `AdwAlertDialog` with its entries and an inline error label as the extra child. An alert dialog closes on any response, so it validates as the user types and keeps its confirm response disabled while the text is invalid. The shortcuts window is an `AdwDialog` built from the command catalog. `GtkShortcutsWindow` is deprecated in GTK 4.18 and later. `AdwShortcutsDialog` needs libadwaita 1.8, which Ubuntu 24.04 does not have. Instantiates R17, R25.
- KTD9. **Bookmark markers use `GtkScale` marks.** Hover and right-click map the pointer's x position to a time over the scale's trough. That mapping is one pure function shared by the tooltip and both context menus, so it can be unit-tested. A bookmark counts as "near" within 5 px, the same tolerance as `PlaybackSlider.bookmark(near:)` on macOS. Instantiates R15, R16.
- KTD10. **The indicator is an overlay on the video, in the existing `GtkOverlay`.** It binds `model.indicator` through `ObservationBridge`. Its timeout is the model's. A table in `PlayerGTK` maps the SF Symbol names in `PlaybackIndicator.symbol` to symbolic icon names, with a neutral fallback icon for names not in the table. Instantiates R26, R27.

### High-Level Technical Design

```mermaid
flowchart TB
  Model[PlayerModel - shared]
  Session[Now-playing session - shared, KTD1]
  Entry[Time-entry rules - shared, KTD2]
  Catalog[Linux command catalog, KTD3]
  Keys[Shortcut controller]
  Menus[Header menu and video context menu]
  Help[Shortcuts dialog]
  MPRIS[MPRIS adapter - GDBus, KTD5]
  Bus[(Session bus: GNOME panel, media keys, playerctl)]
  Mac[macOS MediaRemoteController]
  Timeline[Timeline marks, tooltip, context menu]
  Dialog[Time dialog]
  Indicator[Indicator overlay]

  Model --> Session
  Session --> MPRIS
  Session --> Mac
  MPRIS <--> Bus
  Model --> Catalog
  Catalog --> Keys
  Catalog --> Menus
  Catalog --> Help
  Entry --> Dialog
  Catalog --> Dialog
  Model --> Timeline
  Timeline --> Dialog
  Model --> Indicator
```

The MPRIS mapping is shown below. MPRIS volume is 0–1 and the model's volume is 0–100.

| MPRIS member | Source or effect |
|---|---|
| PlaybackStatus | Session state: Playing, Paused or Stopped (R2, R7) |
| Metadata | `mpris:trackid` (a per-open object path), `xesam:title`, `mpris:length` in µs, `mpris:artUrl` once captured (R2) |
| Position | Read from the model when asked (R2) |
| CanPlay, CanPause, CanSeek, CanControl | True while a file is loaded. CanControl is always true (R7) |
| CanGoNext, CanGoPrevious | The adjacent-file check, the same as macOS `canHandle` (R3) |
| Volume | The model volume divided by 100. Setting it writes back (R6) |
| Play, Pause, PlayPause, Stop, Next, Previous | The session actions (R3). Stop pauses, as macOS pause does |
| Seek, SetPosition | The model seek. SetPosition ignores a stale track id, as the specification says. A `Seeked` signal follows (R4) |
| Raise, Quit | Present the window, or quit the application through the normal shutdown path that saves progress (R5) |

### Assumptions

- The GNOME panel on Ubuntu 26.04 shows MPRIS players and their art from `file://` URLs, and media keys route through gsd-media-keys to the most recent MPRIS player.
- `gtk_file_launcher_open_containing_folder` (GTK 4.10) selects the file in Nautilus on the owner's desktop.
- The `swift:6.2-noble` CI container can install `dbus` and run the test script under `dbus-run-session`.

### Risks

- **MPRIS position drift in the panel.** If `Seeked` is not sent on every discontinuity, the panel's progress drifts. The adapter therefore subscribes to `model.playbackDiscontinuity`, as the macOS controller does.
- **Single-letter keys inside dialogs and menus.** B, N, P and the others must not fire while the time dialog or a menu is open. `AdwDialog`s are drawn inside the window, so the guard also checks for a presented dialog (KTD3). Popover menus are separate surfaces whose keys should not reach the window's controller; the manual check confirms this, and AE11 is checked by hand.
- **The macOS refactors in U1 and U2.** These are the only macOS changes. The macOS unit tests, the energy-behavior smoke test (which drives `MediaRemoteController`) and the macOS CI smoke job must stay green.
- **Black or misleading cover art.** The capture timing is a heuristic (KTD6). A wrong frame is cosmetic, and the art never blocks playback.

### Deferred to Implementation

- The exact delay before a cover capture on files that start at 0:00, chosen so the first visible scene is used.
- The trough geometry used for the pointer-to-time mapping (KTD9), which depends on the theme's scale padding.
- Icon names in the symbol table (KTD10), chosen from icons Adwaita ships.

---

## Implementation Units

### U1. Shared now-playing session

**Goal:** Move now-playing state and media-command handling out of the macOS controller into `PlayerPresentation`, and add seek, set-position and volume.

**Requirements:** R2, R3, R4, R6, R7, R8 (KTD1)

**Dependencies:** none

**Files:**
- `Sources/PlayerPresentation/NowPlayingSession.swift` (new)
- `Sources/Player/MediaRemoteController.swift`
- `Tests/PlayerPresentationTests/NowPlayingSessionTests.swift` (new). These run on both platforms against `FakePlaybackEngine`. They catch command and state mapping, and miss the OS media frameworks.

**Approach:**
1. The session holds a weak model. It exposes a snapshot (title, duration, position, state, volume, has-video, can-previous, can-next) and the actions play, pause, toggle, previous, next, seek by offset, set position and set volume.
2. It emits one change signal. The signal fires from an `ObservationBridge` over the properties the macOS controller watches today plus `volume`, and from `playbackDiscontinuity`. It reports seeks separately so MPRIS can send `Seeked`.
3. `MediaRemoteController` keeps the `MPRemoteCommandCenter` and `MPNowPlayingInfoCenter` calls. It reads the snapshot and calls the session actions. Its `handle` return statuses stay the same.

**Patterns to follow:** the current `MediaRemoteController.handle`, `canHandle` and `refresh` logic, and the `ObservationBridge` use in GTK views.

**Test scenarios:**
- With nothing loaded, the snapshot is stopped and every action is a no-op.
- With a file loaded and paused, play unpauses, and a second play does nothing.
- Toggle flips the paused state.
- In a folder of three files with the middle one open, previous and next are available. Next opens the third file and the snapshot title follows.
- On the last file in its folder, next is unavailable, and calling it leaves the same file open.
- Seek by +30 s from 10:00 lands at 10:30 and reports a seek. Seeking past the end clamps to the duration.
- Set position to 5:00 lands at 5:00 and reports a seek.
- Setting volume to 0.5 makes the model volume 50, and changing the model volume changes the snapshot volume.
- Pausing, seeking, a volume change, a file change and end of file each fire the change signal.

**Verification:** the new tests pass on Linux and macOS, and the macOS energy-behavior smoke test passes unchanged in CI.

### U2. Shared time entry and command availability

**Goal:** Move the dialog's time-entry rules to `PlayerPresentation`, and add the model availability properties the Linux catalog needs.

**Requirements:** R13, R17, R18, R22 (KTD2, KTD4)

**Dependencies:** none

**Files:**
- `Sources/PlayerPresentation/TimeEntry.swift` (new)
- `Sources/PlayerPresentation/PlayerModel.swift`
- `Sources/Player/JumpToTimeView.swift`
- `Tests/PlayerPresentationTests/TimeEntryTests.swift` (new)
- `Tests/PlayerPresentationTests/PlayerModelTests.swift`

**Approach:**
1. `TimeEntry` has three modes: jump, bookmark and edit bookmark. Each gives the dialog its title, its action-button title, the prefilled time and label, and validates input against the duration with the macOS error text. Applying it runs the same model calls as `JumpToTimeView.jump()`.
2. `JumpToTimeView` keeps its SwiftUI layout and delegates to `TimeEntry`.
3. Availability properties go on `PlayerModel` where they are more than a single comparison: can bookmark, has chapters, can restore bookmarks and can jump to time. Their conditions are the `validateMenuItem` cases in `Sources/Player/PlayerApp.swift`, without the macOS-only sheet checks.

**Test scenarios:**
- Jump mode starts empty. Bookmark mode at 12:30.4 prefills "12:30.4". Edit mode prefills the bookmark's time and label.
- "1:02:03", "62:03" and "3723" all parse to 3723 s.
- "abc" and a time past the duration are rejected with "Enter a valid time between 0:00 and ‹duration›."
- Editing a bookmark at 12:30.45 without touching the time keeps 12:30.45 and changes only the label.
- Bookmark mode with a label adds a labelled bookmark at that time.
- The availability properties are false with nothing loaded, and false for bookmarks before the duration is known. They are true for chapters only when the file has chapters, and true for restore only after a removal.

**Verification:** the new and extended tests pass on both platforms, and the macOS jump-to-time sheet behaves as before.

### U3. Indicator overlay

**Goal:** Show the model's indicator over the video on Linux, in a window and in fullscreen.

**Requirements:** R26, R27 (KTD10)

**Dependencies:** none

**Files:**
- `Sources/PlayerGTK/IndicatorOverlay.swift` (new)
- `Sources/PlayerGTK/MainWindow.swift`
- `Tests/PlayerGTKTests/IndicatorIconsTests.swift` (new). It checks only the symbol table; rendering is checked by hand.

**Approach:**
1. A centered, OSD-styled box holds an icon, the text, an optional level bar for `progress` and an optional secondary line for `chapterName`. It goes in the player page's overlay, above the video and below the controls revealer.
2. The overlay binds `model.indicator`, shows or hides with a crossfade, and does not take pointer input, so it never blocks clicks on the video.

**Patterns to follow:** the `controlsRevealer` overlay and its `ObservationBridge` binding in `MainWindow.swift`.

**Test scenarios:**
- Every symbol `PlayerModel` passes to `showIndicator` maps to an icon name. The test lists them from the model source.
- An unknown symbol maps to the fallback icon.

**Verification:** pressing ↑ shows the volume with a level bar, B shows "Bookmarked 12:30", and both clear on their own after the model's timeout, in a window and in fullscreen.

### U4. Command catalog, actions and keyboard

**Goal:** Build the Linux command catalog with its actions and bind every R9 key through it.

**Requirements:** R9, R10, R11, R12, R13 (KTD3, KTD4)

**Dependencies:** U2, U3

**Files:**
- `Sources/PlayerGTK/PlayerCommands.swift` (new)
- `Sources/PlayerGTK/MainWindow.swift`
- `Sources/PlayerGTK/TimeDialog.swift` (new)
- `Tests/PlayerGTKTests/PlayerCommandsTests.swift` (new). It catches table mistakes (duplicate keys, missing groups, excluded features) and misses real key delivery.

**Approach:**
1. Define one catalog entry per R9 row, plus key-less entries for menu-only commands (Remove All Bookmarks, Restore Removed Bookmarks). Triggers for shifted symbol keys are written with the shifted keyval, such as `braceleft` for Shift+[. Each entry has its group, triggers in GTK accelerator syntax, an availability closure over the model (U2 properties) and an action. Window-level actions (fullscreen, history, open, close, quit) call `MainWindow`.
2. Register each entry as a `GSimpleAction` on the window. Re-evaluate its enabled state when the model's loaded file, duration, chapters, bookmarks or removed bookmarks change.
3. Replace the hand-written `add(...)` calls in `installShortcuts` with a loop over the catalog. Keep the typing guard (R12) and the Escape-only-in-fullscreen rule. Turn off the navigation view's pop-on-escape so Esc in a window does not leave the player, as on macOS.
4. Keep the previous/next file keys active while the "up next" prompt shows, as `handleNextFilePromptKey` does on macOS.
5. `TimeDialog` presents an `AdwAlertDialog` driven by `TimeEntry` for jump to time and bookmark a time (KTD8). U5 reuses it for editing. The time field has focus with its text selected when the dialog opens. While `TimeEntry` rejects the text, the error shows under the field and the confirm response is disabled. Enter confirms only when the response is enabled, and Cancel or Esc closes the dialog with no change.
6. Ctrl+Shift+O opens the subtitle picker through `model.openPanel(subtitles: true)`. U6 adds the Ctrl+R entry with the revealer.

**Execution note:** write `PlayerCommandsTests` first. The catalog is pure data and pins R9–R11 before any GTK wiring.

**Test scenarios:**
- Covers AE5. Right maps to a +10 s skip and Shift+Right to +5 s. Alt+Left maps to the previous chapter, not history.
- Ctrl+Shift+H maps to history.
- No trigger appears twice in the catalog.
- Every R9 row except Show in Files (added in U6) has an entry with exactly the listed triggers, including F7/F8/F9, F11, Ctrl+?, Ctrl+/ and F1.
- Alt+Left on a file without chapters is consumed and leaves the player page open.
- No entry exists for any feature under Scope Boundaries › Deferred (R10).
- Every entry belongs to one of the five R25 groups.
- Covers AE6. With no chapters, the chapter commands are unavailable, and activating one changes nothing.

**Verification:** each R9 key works in the running app. Keys typed into the time dialog land in its fields (AE11).

### U5. Timeline bookmarks and history count

**Goal:** Show, create, edit and remove bookmarks on the Linux timeline, and show the bookmark count on history rows.

**Requirements:** R14, R15, R16, R17, R18, R19 (KTD9)

**Dependencies:** U4

**Files:**
- `Sources/PlayerGTK/ControlsBar.swift`
- `Sources/PlayerGTK/TimelineBookmarks.swift` (new)
- `Sources/PlayerGTK/HistoryPage.swift`
- `Tests/PlayerGTKTests/TimelineBookmarksTests.swift` (new). It tests the pointer-to-time and near-marker math, not drawing.
- `Tests/PlayerPresentationTests/PlayerModelTests.swift`: the bookmark persistence scenarios.

**Approach:**
1. Rebuild the scale marks whenever `model.bookmarkList` or the duration changes.
2. A `query-tooltip` handler uses the shared mapping. Elsewhere it shows the time under the pointer, and over a marker it shows `model.bookmarkTitle` in its place.
3. A secondary-button click gesture opens a `GtkPopoverMenu` at the pointer. Over a marker it offers Go to Bookmark ‹time›, Edit Bookmark… and Remove Bookmark. Elsewhere it offers Bookmark ‹time›. These mirror `PlaybackSlider.menu(for:)`.
4. Edit Bookmark… calls `model.beginEditingBookmark` and opens `TimeDialog` in edit mode.
5. On history rows with `bookmarkCount > 0`, add a bookmark icon with the count as a suffix, with the macOS tooltip and accessible label ("1 bookmark" or "N bookmarks").

**Patterns to follow:** `Sources/Player/PlaybackSlider.swift` (`bookmark(near:)`, `menu(for:)`) and the row suffixes in `HistoryPage.swift`.

**Test scenarios:**
- On a 1000 px trough over 100 s, x = 500 maps to 50 s. x below 0 clamps to 0, and x above the width clamps to the duration.
- A marker 4 px from the pointer counts as near and one 6 px away does not. When two markers are within 5 px, the closer one wins.
- Covers AE7. Adding a bookmark, saving and reopening the file through the model brings the bookmark back. This extends `PlayerModelTests` with the Linux attribute name.
- Covers AE8. A record written under the macOS attribute name yields no bookmarks when read with the Linux name.

**Verification:** markers appear and update, the hover tooltip and both context menus work, and history rows show the count.

### U6. Main menu, context menu and Show in Files

**Goal:** Add the header-bar main menu and the video context menu from the catalog, the "When a File Finishes" choice and a working Show in Files.

**Requirements:** R20, R21, R22, R23, R24 (KTD3, KTD7)

**Dependencies:** U4, U5

**Files:**
- `Sources/PlayerGTK/PlayerMenus.swift` (new)
- `Sources/PlayerGTK/MainWindow.swift`
- `Sources/PlayerGTK/LinuxEnvironment.swift`
- `Tests/PlayerGTKTests/PlayerMenusTests.swift` (new). It checks the menu model's structure, not popover rendering.

**Approach:**
1. One function builds the `GMenu` model. It has sections for File, Playback, Bookmarks, Chapters, When a File Finishes, and Help/Quit. Each item has its catalog action and the display accelerator. The Bookmarks and Chapters sections list the file's bookmarks and chapters, and are rebuilt when those change.
2. A `GtkMenuButton` with the "open-menu-symbolic" icon in the player header bar uses the model as its primary menu. The history page header gets the same button; items that need a file are unavailable there.
3. A secondary click on the video area opens a `GtkPopoverMenu` from the same model at the pointer. This also works in fullscreen.
4. "When a File Finishes" is a stateful string action over `settings.nextFileBehavior`, rendered as radio items with the `NextFileBehavior` titles.
5. `LinuxFileRevealer` implements `FileRevealer` with `GtkFileLauncher` (`reveal` selects the file; `openFolder` opens the folder). It is passed into `PlatformEnvironment` in `LinuxEnvironment.make`. Add the Show in Files catalog entry (Ctrl+R) here.

**Test scenarios:**
- The menu model contains every catalog command whose group appears in menus. Each item's action name and accelerator attribute match the catalog.
- With three bookmarks, the Bookmarks section lists three items titled by `bookmarkTitle`, in time order.
- With no chapters, the Chapters list is empty and its navigation items are disabled.
- Choosing "Return to history" stores `.history`, and the next end of file follows it. This reuses the existing next-file model tests.
- The Linux environment's revealer is not the no-op revealer.

**Verification:** both menus open with matching items, Covers AE10 in fullscreen, and Show in Files opens Files with the video selected.

### U7. Keyboard shortcuts dialog

**Goal:** Add the shortcuts window generated from the catalog.

**Requirements:** R25 (KTD3, KTD8)

**Dependencies:** U4

**Files:**
- `Sources/PlayerGTK/ShortcutsDialog.swift` (new)
- `Tests/PlayerGTKTests/PlayerCommandsTests.swift`

**Approach:** an `AdwDialog` holds two columns of the five groups in the macOS order. Each row has a title and key caps rendered from the triggers in GNOME notation (for example "Ctrl+J"), and the footer note says "Timing adjustments are 0.1 seconds." Ctrl+/, Ctrl+? and F1 toggle it, and the main menu opens it.

**Patterns to follow:** `Sources/Player/ShortcutSheet.swift` for grouping and order.

**Test scenarios:**
- The dialog's row data, built from the catalog entries that have triggers, has the five groups in the macOS order and no deferred features. Key-less entries do not appear.
- Rendering the triggers for "Previous / next file" gives "P / N · F7 / F9".

**Verification:** the dialog lists every R9 row and closes with Esc.

### U8. MPRIS service

**Goal:** Register Player as an MPRIS player backed by the shared session, with cover art.

**Requirements:** R1–R8 (KTD5, KTD6)

**Dependencies:** U1

**Files:**
- `Sources/PlayerGTK/MPRIS.swift` (new): the GDBus adapter and introspection XML.
- `Sources/PlayerGTK/MPRISState.swift` (new): a pure mapping from the session snapshot to MPRIS property values, so it can be tested without a bus.
- `Sources/PlayerGTK/CoverArt.swift` (new)
- `Sources/PlayerGTK/PlayerApplication.swift`
- `Sources/CGtk4/shim.h`, if GIO's D-Bus headers need to be listed explicitly.
- `Tests/PlayerGTKTests/MPRISStateTests.swift` (new)
- `Tests/PlayerGTKTests/MPRISBusTests.swift` (new). It runs only when a session bus is present and catches the real registration, method calls and signals.
- `scripts/test-linux.sh`
- `.github/workflows/ci.yml`: install `dbus` in the Linux job.

**Approach:**
1. When the application starts, own the bus name and register both interfaces. Release them on shutdown.
2. Method calls go to the session actions. `Raise` presents the window, and `Quit` calls `g_application_quit` so the existing shutdown saves progress.
3. When the session's change signal fires, compute the new property values with `MPRISState`. Emit `PropertiesChanged` with only the values that differ, and emit `Seeked` for discontinuities.
4. `CoverArt` asks the engine for an mpv `screenshot-to-file` (video only, JPEG) into the cover cache when the timing rule in KTD6 is met. It publishes the art URL once the file exists, and clears it when the file changes.
5. `test-linux.sh` wraps `swift test` in `dbus-run-session` when that command exists, so the bus tests run in CI and skip elsewhere.

**Patterns to follow:** `Sources/PlayerGTK/GTK/Signals.swift` for retained Swift closures passed through C callbacks, and `GLibScheduler` for main-loop delivery.

**Test scenarios:**
- Covers AE3. With nothing loaded, the state is Stopped, CanPlay, CanSeek, CanGoNext and CanGoPrevious are false, and Metadata holds only the no-track id.
- A paused 23:20 file named `Show 01.mkv` gives PlaybackStatus Paused, `xesam:title` "Show 01" and `mpris:length` 1 400 000 000.
- Volume 80 is published as 0.8.
- Changing only the paused state yields a diff that contains only PlaybackStatus.
- Opening another file gives a new track id. SetPosition with the old track id is ignored.
- Bus test: after startup, `org.mpris.MediaPlayer2.app.player.Player` is on the bus, and Identity reads "Player".
- Bus test, Covers AE4: calling Seek with +30 000 000 µs on a model at 10:00 moves it to 10:30 and emits `Seeked` with 630 000 000.
- Bus test, Covers AE1: calling PlayPause flips the model and emits `PropertiesChanged` with the new PlaybackStatus.
- A failed screenshot leaves `mpris:artUrl` absent and logs nothing to the user.

**Verification:** `playerctl -l` lists Player, the GNOME panel shows title, art and state, and AE1 and AE2 pass by hand. AE3 and AE4 pass through the U8 unit and bus tests.

---

## Verification Contract

| Check | Command or step | Proves |
|---|---|---|
| Linux build | `scripts/build-linux.sh debug` | The GTK app builds against the system GTK, libadwaita and mpv |
| Linux tests | `scripts/test-linux.sh` (under `dbus-run-session` when available) | U1–U8 test scenarios, including the bus tests |
| macOS tests | `scripts/test.sh` on the macOS CI runner | U1 and U2 shared tests, with no macOS regression |
| macOS smoke | The existing macOS CI smoke job | `MediaRemoteController` and `JumpToTimeView` behave as before (R7 of the port plan) |
| AppImage | The CI AppImage build | MPRIS and the dialogs work with the libraries bundled for Ubuntu 24.04 |
| Manual GNOME check | On Ubuntu 26.04: AE1, AE2 and AE5–AE11, Show in Files, and the indicator in fullscreen | The visual and desktop-integration behavior the unit tests cannot reach |

---

## Definition of Done

- Every requirement R1–R27 is met, and AE1–AE11 hold, by test or by the manual check above.
- `scripts/test-linux.sh` and the macOS CI jobs are green.
- The Linux job installs `dbus`, and the bus tests ran rather than skipped there.
- No shortcut, menu item or shortcuts-dialog row exists for a deferred feature.
- The README's Linux section lists media keys, bookmarks and the keyboard shortcuts as supported.
- No experimental or abandoned code from approaches that did not pan out remains in the diff.

---

## Deferred / Open Questions

These are review items left for the author. They do not block implementation.

### From 2026-12-10 review

- **The Objective promises every Mac menu command, but deferred features are excluded** — Goal Capsule, Objective (P2, coherence, confidence 75)

  Read alone, the Objective says every Mac menu-bar command and every Mac shortcut works on Linux. The Scope Boundaries and the shortcut requirements exclude the features deferred to later Linux areas, so the Objective cannot be checked as written.

  Change: say that the macOS shortcuts and menu-bar commands for the features in this area work and are reachable.

- **Cover capture timing conflicts with "when the file opens"** — Product Contract, the published-metadata requirement (P2, coherence, confidence 75)

  The requirement says the cover is taken when the file opens. The planned capture waits for the resume frame, or for a few seconds of playback on files that start at 0:00, so that the cover is not a black first frame. The Product Contract outranks the planning decisions, so an implementer following that order would capture at open and get the black frame.

  Change: say the cover is taken once, shortly after the file starts playing.
