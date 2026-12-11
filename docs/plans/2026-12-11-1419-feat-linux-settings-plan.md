---
title: Linux Settings Window - Plan
type: feat
date: 2026-12-11
topic: linux-settings
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Linux Settings Window - Plan

## Goal Capsule

- **Objective:** On Linux, the preferences macOS lets users change can be changed too: light or dark appearance, playback quality and behavior, remembered track choices, and automatic intro and outro skipping. This plan covers only the Settings window and the preferences listed below. Subtitle appearance, themes, timeline thumbnails, Finder, OpenSubtitles and TVmaze settings are not active scope.
- **Product authority:** the repository owner, who is also the only user. Wording and behavior follow the macOS Settings window unless a requirement below says otherwise.
- **Means:** an `AdwPreferencesDialog` over the shared `PlaybackPreferences` (KTD4), a shared fingerprint-storage preference (KTD1), a UPower power source (KTD2) and a Linux appearance preference (KTD3).
- **Branch and delivery:** one pull request from a new branch created from `feat/linux-intro-outro-skip` (PR #23), targeting that branch while #23 is open.
- **Stop conditions:** stop and ask if a change would alter macOS behavior or require editing `Sources/Player`, or if a needed GTK or libadwaita API is missing on Ubuntu 24.04 (GTK 4.14, libadwaita 1.5).
- **Finishes and ships:** the implementing agent builds, tests in the `swift:6.2-noble` container, and opens the PR. The owner runs the manual GNOME checks in the Verification Contract and merges.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: changed: after trying the app, the owner asked for the macOS color themes (R3, R4, R17–R20, AE6; themes no longer out of scope). Earlier: R2 now has two pages (Appearance, Playback) with Intros and outros as a Playback section, as on macOS, and R11 adds the volume reset macOS does; both confirmed by the owner after document review. The three Deferred-to-Planning questions are answered by KTD1, KTD2 and KTD4 and were removed.

### Summary

The Linux player gets a Settings window, opened with Ctrl+, and from the main menu, with two pages, as on macOS: Appearance (System, Light or Dark) and Playback (rendering quality with a battery-aware Automatic mode, volume, what follows a finished file, remembered track choices, intros and outros with automatic skipping and fingerprint storage, and restore defaults). Wording matches macOS.

### Problem Frame

Every preference on Linux is stuck at its default. Automatic intro and outro skipping, deferred in PR #23 because there was nowhere to turn it on, cannot be enabled. The rendering quality cannot be lowered to save power, and its Automatic mode always behaves as High Quality because the Linux app assumes AC power. Remembered track choices cannot be inspected or cleared. The shared player model already reads all of these, so only the Linux surface, battery detection and two macOS-only preferences are missing.

### Key Decisions

- **Match the macOS Settings wording and behavior for the preferences that exist on Linux.** Carries the parity decision of the earlier Linux areas. Governs R1–R15.
- **Automatic rendering quality detects the battery on Linux.** Governs R6, R7. (session-settled: user-directed — chosen over dropping Automatic and over keeping Automatic as always High Quality: same behavior as macOS.)
- **Settings mirrors the macOS page layout.** Intros and outros is a section of Playback above Restore playback defaults, so the reset never changes a page the user cannot see. Governs R2, R11. (session-settled: user-directed — chosen over a separate Intros and outros page.)
- **Appearance matches macOS: System, Light and Dark plus the macOS color themes and theme editor.** Governs R3, R4, R17–R20. (session-settled: user-directed — chosen after trying the app, over System/Light/Dark only and over a later branch.)
- **Preferences stay per platform.** Linux keeps its own values, as it already does for progress and bookmarks; changing a setting on macOS does not change Linux. Governs R16.

### Requirements

**Window**

- R1. A Settings window opens with Ctrl+, and from the main menu as "Settings…", and the shortcuts window lists Ctrl+,.
- R2. It has the pages Appearance and Playback. Playback holds the sections Video rendering, Playback behavior, Audio and subtitle choices, and Intros and outros, in that order, followed by "Restore playback defaults", as on macOS. Every change applies immediately, including during playback, and persists across launches.

**Appearance**

- R3. Appearance offers System, Light and Dark, defaulting to Dark as on macOS; System follows GNOME's light or dark setting.
- R4. Choosing Light or Dark switches the whole app at once, including the player and history pages, to the selected theme's light or dark palette.
- R17. Appearance shows the themes as cards: Mineral (default), Graphite, Paper and the user's saved themes, each previewed in the current mode; selecting one applies it at once.
- R18. Each palette is an accent and a background color. The whole app follows the active palette: backgrounds, text and controls adapt to the background for readable contrast, and accent-colored controls use the accent.
- R19. "Customize…" (built-in) or "Edit theme…" (saved) opens an editor with a name, a Light/Dark palette switch, accent and background pickers with their hex values, "Reset this palette", a live preview, and Cancel / "Save theme". Names must be non-empty, at most 60 characters and unique (macOS messages). Customizing a built-in saves a copy named "<name> Copy". Saved themes also offer "Duplicate…" and "Delete…" (with the macOS confirmation; deleting the active theme switches to Mineral).
- R20. "Reset appearance" selects Mineral in Dark mode and keeps saved themes.

**Playback**

- R5. Rendering quality offers Efficient (default), High Quality and Automatic, with the macOS help text that it applies immediately.
- R6. Automatic uses High Quality on AC power and Efficient on battery, and switches when the power source changes while a file is loaded, as on macOS.
- R7. While media is loaded in Automatic mode, plugging or unplugging AC briefly shows the active quality in the on-screen indicator, including while paused.
- R8. "Remember volume between launches" turns volume and mute memory on or off.
- R9. "When a file finishes" offers Ask every time, Always load next, Return to history and Never load next, and always shows the same value as the main menu's choice.
- R10. "Remember choices for new files" turns remembered audio and subtitle choices on or off, shows the remembered audio and subtitle choice or "File default" (and "Off" for subtitles turned off), notes that tracks without a language tag cannot be matched, and offers "Clear remembered choices".
- R11. "Restore playback defaults" resets these playback and intro settings to their macOS defaults (Efficient, remember volume on with volume 80, Ask every time, remember choices on with none remembered, automatic skipping off, 100 MB fingerprint limit), without touching appearance.

**Intros and outros (a Playback section)**

- R12. "Automatically skip intros" and "Automatically skip outros" can be turned on separately, both off by default, with the macOS help text. Automatic skipping then follows the shared rules: only during active playback, at most once per segment per session, and never after pausing, scrubbing or dismissing.
- R13. "Fingerprint storage limit" offers 25, 50, 100 (default), 250, 500 or 1,000 MB, or Don't save, and shows the storage currently used.
- R14. Lowering the limit, or choosing Don't save, removes the least recently used fingerprints until the store fits, as on macOS.
- R15. "Clear stored fingerprints" removes cached fingerprints and results while keeping dismissed intros and outros.

**Storage**

- R16. Linux stores its settings separately from macOS; the two never share a preferences file.

### Acceptance Examples

- AE1. **Covers R6, R7.** Given Automatic quality and a playing video on a laptop on AC power, when the user unplugs it, playback switches to Efficient and the indicator briefly shows the active quality.
- AE2. **Covers R9.** Given "Always load next" chosen in Settings, the main menu's "When a File Finishes" shows Always load next; changing it in the menu updates Settings.
- AE3. **Covers R12.** Given "Automatically skip intros" on and a detected intro, playback entering the intro seeks past it once; after seeking back into it, it plays.
- AE4. **Covers R15.** Given a dismissed intro, "Clear stored fingerprints" leaves it dismissed.
- AE6. **Covers R17–R19.** Given Mineral in Dark, choosing Customize…, changing the dark accent and saving shows "Mineral Copy" selected with the new accent across the app; Mineral is unchanged.
- AE5. **Covers R3, R4.** Given GNOME in dark mode and Light chosen in Settings, the app shows its light style; choosing System returns it to dark.

### Scope Boundaries

- Subtitle appearance (font, size, outline, background, position, ASS override): needs mpv 0.38, newer than Ubuntu 24.04's.
- Controller layout (macOS-only controller options) and the macOS app icon recolor.
- "Show timeline thumbnails on hover": Linux has no timeline previews yet.
- Finder, OpenSubtitles and TVmaze settings: those features are not on Linux.
- Sharing preference values between macOS and Linux.

### Dependencies / Assumptions

- Depends on PR #23 (`feat/linux-intro-outro-skip`) for intro and outro detection.
- The shared `PlaybackPreferences` already holds rendering quality, volume memory, next-file behavior, track choices and automatic skipping; the fingerprint limit and appearance mode live only in the macOS target today.
- Battery state is available from UPower on the GNOME desktops the AppImage targets; without UPower the app keeps assuming AC power.

### Sources / Research

- `Sources/Player/PlayerPreferences.swift` (Playback page, `resetPlayback`, fingerprint storage) and `Sources/Player/EpisodePreferencesView.swift` (Intros and outros section of the Playback page): the macOS wording and defaults.
- `Sources/PlayerPresentation/PlaybackSettings.swift`: the shared preferences.
- `Sources/PlayerPresentation/PlayerModel.swift`: `powerSourceChanged`, the rendering-quality resolution and the automatic-skip gate.
- `Sources/PlayerPresentation/PlatformEnvironment.swift`: `PowerSourceService`, which Linux fills with `AlwaysOnACPower` today.
- `docs/guide.md` (macOS): "Playback preferences and navigation" and "Episode intros and outros".
- `docs/plans/2026-12-11-1304-feat-linux-intro-outro-skip-plan.md`: the deferral of automatic skipping to this window.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **The fingerprint limit becomes a shared preference, and a shared helper measures, trims and clears the store; macOS code is not touched.** `PlaybackPreferences` gains `fingerprintStorageMB` (one of 0, 25, 50, 100, 250, 500, 1,000; default 100), stored in the same `playbackPreferences` dictionary under the key macOS already uses, so the setting means the same on both platforms. A small helper in `PlayerPresentation` wraps the existing `IntroCacheStorage` (`usageBytes`, `enforceLimit()`, `clear()`) on a background queue and reports usage back on the main scheduler, pointed at `environment.storage.introCache`. `PlaybackPreferences` only stores the limit; the Linux app is the one owner of the process-wide `IntroCacheStorage.maximumBytes`, setting it from its single preferences instance at launch and on every change, including a reset. The helper takes an explicit byte budget and builds `IntroCacheStorage(directory:maximumBytes:)`, so tests never touch the process-wide value shared by every test in the run. The macOS target keeps its own copy of this logic for now; unifying it is follow-up work. Instantiates R13–R15.
- KTD2. **Linux reads UPower's `OnBattery` through a GDBus proxy on the system bus.** A `LinuxPowerSource` conforming to `PowerSourceService` creates an asynchronous `GDBusProxy` for `org.freedesktop.UPower` at `/org/freedesktop/UPower`, reads the cached `OnBattery` property, and calls `onChange` on `g-properties-changed` when the value flips. Like macOS `PowerSourceMonitor`, it takes an injectable reader so its de-duplication and change logic are unit-tested without a bus. Without UPower it reports AC power. `LinuxEnvironment.make` passes it into `PlatformEnvironment`. Instantiates R6, R7. (session-settled: user-directed — chosen over dropping Automatic or leaving it as High Quality.)
- KTD3. **Appearance and themes are a Linux preference mirroring the macOS model, applied through `AdwStyleManager` plus one application CSS provider.** A pure theme model in `PlayerPresentation` (hex palettes, luminance-based contrast, counterpart palette, the three built-ins with the macOS hex values, name validation) is a Linux copy of the macOS `Theme.swift` rules; macOS code is not touched. Stored like macOS (`appearancePreferences` dictionary with `skin` and `appearance`; saved themes as JSON under `themes`), default Mineral and Dark. Applied at startup and on change: the color scheme is forced light or dark by the palette's background (System leaves it to GNOME and picks the palette from the resulting mode), and libadwaita's named colors (`@define-color` for accent, window, view, headerbar, card, popover, dialog, sidebar backgrounds and their foregrounds) are overridden at application priority. Instantiates R3, R4, R17–R20. (session-settled: user-directed.)
- KTD4. **Settings is an `AdwPreferencesDialog` (libadwaita 1.5) with two `AdwPreferencesPage`s, Appearance and Playback.** Rows are `AdwSwitchRow` (1.4), `AdwComboRow` over a `GtkStringList` (1.0) and `AdwActionRow` with plain buttons; `AdwButtonRow` (1.6) is not used. Controls bind both ways to the `@Observable` `PlaybackPreferences` through `ObservationBridge`, so values changed elsewhere (the menu, playback writing remembered tracks) show live. The dialog closes on Escape by itself; the window ignores shortcuts while a dialog is open, so the dialog adds its own Ctrl+, to close. Focus returns to the main window on close. Instantiates R1, R2.
- KTD5. **Every settings change is written to disk at once.** Linux Foundation writes defaults only on `synchronize()`, which today runs at shutdown; the preferences call it after each change made from Settings. Instantiates R2.
- KTD6. **The menu's "When a File Finishes" follows the shared value.** MainWindow keeps the stateful action that `PlayerMenus.installActions` returns and updates its state through `ObservationBridge` whenever `nextFileBehavior` changes. Instantiates R9.
- KTD7. **Restore defaults is a shared method.** `PlaybackPreferences.resetPlayback()` mirrors macOS `resetPlayback()` in `Sources/Player/PlayerPreferences.swift` minus the timeline-thumbnail setting Linux lacks: the R11 defaults including `storedVolume` and `unmutedVolume` 80 and `fingerprintStorageMB = 100`; appearance is untouched. Instantiates R11.
- KTD8. **Only GTK 4.14 / libadwaita 1.5 APIs**, checked against the `ADW_AVAILABLE_IN_x_y` annotations, since local headers are newer.

### Assumptions

- The GNOME desktops the AppImage targets run UPower on the system bus; the sandbox-free AppImage can read it.

### Deferred to Implementation

- Exact help-text placement in libadwaita rows (subtitles vs. group descriptions) while keeping the macOS wording.
- Whether the remembered-tracks summary is a row subtitle or its own rows.

### Risks

- **Tests that forbid the feature today.** `commandsForFeaturesLinuxLacksAreLeftOut` forbids "settings" and `<Control>comma`; the shortcut table, the Window & app rows and the menu's last section are pinned. They change deliberately in U5.
- **Two copies of the fingerprint-limit logic** until macOS adopts the shared helper; both use the same stored key and the same PlayerCore storage, so behavior stays consistent.

---

## Implementation Units

### U1. Shared fingerprint limit, reset and appearance preferences

- **Goal:** `PlaybackPreferences` holds the fingerprint limit, the appearance mode and a reset; a shared helper measures, trims and clears the fingerprint store.
- **Requirements:** R3, R11, R13–R16; KTD1, KTD3, KTD5, KTD7.
- **Dependencies:** none.
- **Files:**
  - Modify `Sources/PlayerPresentation/PlaybackSettings.swift`.
  - Create `Sources/PlayerPresentation/FingerprintStorage.swift`.
  - Test `Tests/PlayerPresentationTests/PlaybackPreferencesTests.swift`, `Tests/PlayerPresentationTests/FingerprintStorageTests.swift`.
- **Approach:** add `fingerprintStorageMB` and `appearance` with validation (unknown values fall back to defaults), `resetPlayback()`, and a `synchronize` call after each save from settings. The helper takes a directory and an explicit byte budget, runs `IntroCacheStorage` work on a background queue, and publishes usage on the scheduler.
- **Patterns to follow:** existing keys and `save()` in `PlaybackPreferences`; macOS `refreshFingerprintStorage` in `Sources/Player/PlayerPreferences.swift` (read only); `IntroCacheStorageTests` fixtures.
- **Test scenarios:**
  - A stored limit of 250 survives a fresh `PlaybackPreferences`; an invalid stored value reads as 100.
  - Appearance round-trips system, light and dark; unknown reads as system.
  - `resetPlayback()` restores the R11 defaults and leaves appearance and unrelated keys alone.
  - Covers AE4. With a stored fingerprint and a dismissal in a temp store, clearing leaves usage near zero and the dismissal readable.
  - Lowering the limit below current usage trims the least recently used fingerprint first; a zero limit leaves no fingerprints. These tests pass explicit budgets and leave `IntroCacheStorage.maximumBytes` unchanged.
- **Verification:** shared tests pass on Linux; macOS CI still passes with `Sources/Player` untouched.

### U2. UPower power source

- **Goal:** Linux knows whether it runs on battery, so Automatic quality works.
- **Requirements:** R6, R7; KTD2.
- **Dependencies:** none.
- **Files:**
  - Create `Sources/PlayerGTK/LinuxPowerSource.swift`.
  - Modify `Sources/PlayerGTK/LinuxEnvironment.swift`.
  - Test `Tests/PlayerGTKTests/LinuxPowerSourceTests.swift`.
- **Approach:** async proxy creation; a reader closure (default: proxy's cached `OnBattery`) and a `refresh()` that de-duplicates and calls `onChange`; call `refresh()` once when the proxy is ready, so starting on battery reaches the model; subscribe to `g-properties-changed`.
- **Patterns to follow:** `Sources/Player/PowerSourceMonitor.swift` (reader injection, refresh de-dup); GDBus callbacks in `Sources/PlayerGTK/MPRIS.swift`.
- **Test scenarios:**
  - With a reader returning on-battery, `isOnACPower` is false; flipping the reader and refreshing calls `onChange` once.
  - Refreshing with an unchanged value does not call `onChange`.
  - Starting as AC with a reader that reports battery once the proxy is ready calls `onChange` once from the ready refresh.
  - With no UPower (reader unavailable), it reports AC power.
  - Covers AE1. Through `PlayerModel` with Automatic quality and a loaded file, switching the fake source to battery shows the indicator with the Efficient title and applies Efficient.
- **Verification:** on a laptop, unplugging with Automatic selected switches quality and shows the indicator.

### U3. Settings dialog

- **Goal:** the two-page Settings dialog bound live to the preferences.
- **Requirements:** R1–R15; KTD3, KTD4, KTD5, KTD8.
- **Dependencies:** U1, U2.
- **Files:**
  - Create `Sources/PlayerGTK/SettingsDialog.swift`.
  - Modify `Sources/PlayerGTK/PlayerApplication.swift` (apply appearance at startup), `Sources/PlayerGTK/MainWindow.swift` (keep the concrete preferences, set `IntroCacheStorage.maximumBytes` from them at launch and on change, present the dialog).
  - Test `Tests/PlayerGTKTests/SettingsDialogTests.swift` (pure row-state helpers: combo index mapping, track summary text, storage label).
- **Approach:** Appearance page (one combo row). Playback page in the macOS order: Video rendering (combo with detail text); Playback behavior (volume switch, next-file combo); Audio and subtitle choices (switch, summary rows, clear button disabled when empty); Intros and outros (two switches with help text, limit combo, usage row, clear button); then Restore playback defaults at the bottom. The usage row reads "Used: calculating…" until the helper reports, re-measures after every limit change and clear, and the clear button is disabled while work is in flight. Summary and usage are ordinary titled rows so screen readers read them. Ctrl+, closes the dialog; Escape closes it by itself.
- **Patterns to follow:** `ShortcutsDialog.swift` (AdwDialog and its own key handling), `TimeDialog.swift`, macOS wording in `PlayerPreferences.swift` and `EpisodePreferencesView.swift`.
- **Test scenarios:**
  - Each `VideoRenderingQuality`, `NextFileBehavior` and limit value maps to the right combo index and back.
  - The track summary reads "Audio: File default" and "Subtitles: Off" for subtitles turned off, and the clear button is disabled with nothing remembered.
  - The storage label reads "Used: calculating…" before the first measurement and "Used: 12 MB" for 12,000,000 bytes.
  - A stored limit of 25 MB sets `IntroCacheStorage.maximumBytes` to 25,000,000 when the app's preferences are wired, and resetting restores 100,000,000.
  - Covers AE3. With auto-skip intros on and a forced intro, playback through it seeks past once; after seeking back, it plays.
- **Verification:** on GNOME, every control changes behavior immediately and survives a restart, and Light/Dark switch the app at once.

### U4. Keep the menu's next-file choice in sync

- **Goal:** the menu and Settings always show the same next-file behavior.
- **Requirements:** R9; KTD6.
- **Dependencies:** none.
- **Files:** modify `Sources/PlayerGTK/MainWindow.swift`; test `Tests/PlayerGTKTests/PlayerMenusTests.swift`.
- **Approach:** keep the returned stateful action and bind its state to `nextFileBehavior`.
- **Test scenarios:**
  - Covers AE2. Setting `nextFileBehavior` to Always load next on the preferences updates the action state; changing the action state updates the preferences.
- **Verification:** changing the value in either place shows in the other.

### U5. Settings command, menu item and shortcut

- **Goal:** Ctrl+, and "Settings…" in the main menu open Settings; the shortcuts window lists it.
- **Requirements:** R1; KTD4.
- **Dependencies:** U3.
- **Files:** modify `Sources/PlayerGTK/PlayerCommands.swift`, `Sources/PlayerGTK/PlayerMenus.swift`; tests `Tests/PlayerGTKTests/PlayerCommandsTests.swift`, `Tests/PlayerGTKTests/PlayerMenusTests.swift`.
- **Approach:** a `settings` command (`<Control>comma`, Window & app group, always available) reaching the window through `CommandWindow`; a menu item before Keyboard Shortcuts; drop "settings" and `<Control>comma` from the forbidden lists.
- **Test scenarios:**
  - Ctrl+, maps only to `settings`; no key is bound twice.
  - Activating it asks the window to show Settings, with or without media loaded.
  - The menu's last section lists Settings before Keyboard Shortcuts and Quit.
- **Verification:** all PlayerGTK tests pass with the updated invariants.

### U6. Docs

- **Goal:** the Linux docs describe Settings.
- **Requirements:** R1–R15.
- **Dependencies:** U1–U5.
- **Files:** `README.md`, `docs/guide.md`.
- **Approach:** a Linux "Settings" subsection; replace "Automatic skipping is not available on Linux yet" with how to turn it on; mention battery-aware Automatic quality.
- **Test expectation:** none -- documentation.
- **Verification:** the docs match the shipped behavior.

---

### U7. Themes on Linux

- **Goal:** the macOS themes, theme editor and theme colors across the Linux app.
- **Requirements:** R3, R4, R17–R20, AE5, AE6; KTD3.
- **Files:** new `Sources/PlayerPresentation/Themes.swift` (model, built-ins, validation, preferences storage), new `Sources/PlayerGTK/ThemeStyle.swift` (CSS and color scheme), new `Sources/PlayerGTK/ThemeEditor.swift`; modify `SettingsDialog.swift` (Appearance page), `MainWindow.swift`, `PlaybackSettings.swift` (appearance moves into the theme preferences); tests in `Tests/PlayerPresentationTests/ThemesTests.swift` and `Tests/PlayerGTKTests/SettingsDialogTests.swift`.
- **Approach:** port the pure rules from `Sources/Player/Theme.swift` and the theme parts of `PlayerPreferences` (selection, draft, save, duplicate, delete, reset, name errors); generate CSS from the active palette; theme cards in a flow box drawn from each palette; editor as an `AdwDialog` with `GtkColorDialogButton` (GTK 4.10) and an `AdwAlertDialog` (1.5) for delete.
- **Test scenarios:** built-in palettes and defaults; contrast choice matches macOS for the built-ins and pure red; counterpart keeps hue; name errors; customizing a built-in saves "<name> Copy" and selects it; deleting the active theme selects Mineral; reset keeps saved themes; storage round-trip; generated CSS carries the palette colors; AE6 through the preferences.

## Verification Contract

| Check | Command or action | Proves |
|---|---|---|
| Linux tests in the CI container | `swift:6.2-noble` with the CI apt packages, fresh `.build`, `scripts/build-linux.sh debug` and `scripts/test-linux.sh` | U1–U5 tests on the CI toolchain and GTK 4.14 / libadwaita 1.5 |
| macOS | CI macOS jobs | macOS unchanged (no `Sources/Player` edits) |
| Manual GNOME | Open Settings, change every control, restart the app | R1–R15, AE2, AE3, AE5 |
| Manual battery | On a laptop with Automatic quality, unplug and plug AC during playback and while paused | AE1, R7 |

---

## Definition of Done

- Every requirement R1–R16 is met, and AE1–AE5 hold.
- The Linux suite passes in the `swift:6.2-noble` container, and macOS CI passes.
- The manual GNOME and battery checks pass on the owner's machine.
- No experimental or abandoned code from approaches that did not pan out remains in the diff.
