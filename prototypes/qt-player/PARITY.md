# macOS to Qt parity audit

**12 December 2026 · [Milestone #33](https://github.com/406labs/player/issues/33) · [macOS main at 94b2a5c](https://github.com/406labs/player/tree/94b2a5c) · Original Qt baseline at `7319e21`**

## Implementation update

Settings follows the [appearance requirements](../../docs/brainstorms/2026-11-14-theming-requirements.md). Show the seven shared destinations everywhere and Finder only on macOS. Match the 880 × 780 content area, 168-point sidebar, compact rows and scrollable sections. Use the same rail for preview and playback. Keep prototype preferences isolated and never imply an integration is connected when its service is unavailable.

The audit below records the original baseline at `7319e21`. Keep those observations as regression cases. The current prototype covers all seven in [Smoke.cpp](Smoke.cpp) and [SeekChecks.inc](SeekChecks.inc). See [beta qualification](BETA.md) for the current matrix and unresolved platform checks.

| Area | Now in the prototype | Still to verify or port |
| --- | --- | --- |
| Playback | Held scrubbing, accumulated skips, track-specific timing, pause and EOF handoff, watched restart, exact EOF display, video-only PiP and an [audio-only view](AudioPresentation.qml) with persistent controls. Ask, Always, History and Never completion policies. | Unusual streams, repeated rapid replacements and real keyboard focus across desktops. |
| Saved state | [Qt records](PlaybackStore.cpp), per-file progress checkpoints, stable same-volume identity, [track matching](TrackPreferences.cpp) and [opt-in import and rollback](Migration.cpp) of playback records, history, track choices, legacy and paired palettes. [Mac file bookmarks](SwiftHistory.h) follow same-volume renames when available. | Reused paths, disconnected drives, cross-volume moves and interruptions during live upgrades. |
| Browsing | [History](History.qml) with folder groups, local stills, search, next-file suggestions and removal. [Episodes](Episodes.qml) with progress, search and refresh. | Verify bookmark jumps, covers, series details and missing episodes on large real libraries. |
| Navigation | [Jump, chapters, bookmarks and frame stepping](Navigation.cpp), timeline marks, chapter feedback, [shortcut help](Shortcuts.qml) and a video context menu. | Compare keyframe drafts and refined previews on long-GOP media. Verify bookmark context menus and native keyboard layouts. |
| Settings | [Dedicated window](Preferences.qml), paired palettes, live controller layout, rendering profiles, playback and subtitle options. | Verify native color selection, system palette changes and accessibility at large font sizes. |
| Updates | [About and Updates](UpdatesPage.qml), Stable and Beta checks, verified downloads, [platform installers](UpdateInstall.cpp), [five-runner upgrade rehearsals](BETA.md#packaging-updates) and automated draft packaging. | Verify signing, interactive upgrades and recovery on each desktop before rollout. |
| Services | [TVmaze](TVmaze.cpp) metadata and episode order, [OpenSubtitles](OpenSubtitles.cpp) search, account and downloads, [Finder](FinderTracking.cpp) tags and comments. | Verify live services, credential storage and permission prompts. Tests use offline fixtures and temporary files. |
| Editing | [Visual sync](VisualSubtitleDrawer.qml) with cached waveforms, inline fuzzy search, whole-track and scoped shifts, multi-step undo and direct SRT/ASS export. [Clip editor](ClipDrawer.qml) with focused shortcuts, pause on trim press, FFmpeg export and cancellation during encoding. | The transcript sidebar stays disabled. Verify gestures, native save dialogs and more subtitle formats. |
| Desktop | Native system media controls, display sleep prevention during video playback, macOS menu bar and an F10 menu on Windows and Linux. | Verify media keys, actual lock screens, display sleep and keyboard navigation on hardware. |
| Skipping | [Chapter and audio matching](Segments.cpp), [Chromaprint theme learning](EpisodeAudio.cpp), [optional import](README.md#optional-fingerprint-import), manual and automatic skip, per-file dismissal and cache controls. | Compare additional series and language tracks. The Mac check against Swift on ten episodes of Suits season 9 found the same nine openings and three endings. With no neighboring files, the same segments were detected with some differences in the cuts. |
| Window | Borderless PiP, placement memory, aspect-aware manual resize, live edge and corner snapping during drags, overlay controls and subtitle clearance. Fullscreen inactivity timer follows the three-second rule. | Native inactive-window input, desktops and multiple displays. Wayland controls absolute placement and native resizing. PiP still uses the main Qt window. |

The remaining baseline sections describe the original findings, including the seven reproduced differences. Use the table above when deciding what to work on next.

## Original audit at `7319e21`

All sections below describe the prototype **before** the implementation update above. The shortcut counts, missing services, page inventory and priorities are historical.

### Seven reproduced differences

The existing 61 Qt checks passed on macOS. I then instrumented a temporary copy of [Smoke.cpp](Smoke.cpp) and repeated each scenario twice on Apple silicon, using the same headless Qt renderer, libmpv, a 12.021-second two-track fixture and a separate audio-only file. The probes exercised the real slider and playback actions. They did not inject OS keyboard events. These results apply to this Qt revision on macOS. Retest the same cases on Windows and Linux.

| Reproduction | Observed in Qt | macOS behavior to preserve |
| --- | --- | --- |
| Play, press the timeline, drag to 45%, then hold still | The slider reported pressed. Playback advanced another 0.45–0.49 s during a 450 ms hold. | Pause while held, coalesce preview seeks, commit the final position and restore the prior play state. See [scrubbing](../../Sources/PlayerPresentation/PlayerModel.swift#L1053) and `--seek-test`. |
| Pause at 1 s and invoke two +5 s skips before processing callbacks | Landed at **6 s**, losing the second skip. | Land at **11 s**. Accumulate from the pending target, preserve direction at boundaries and reject stale samples. See [SeekTracker](../../Sources/PlayerCore/SeekTracker.swift). |
| Set audio track 1 to +0.40 s, then switch to track 2 | Track 2 inherited +0.40 s. Returning to the file after another episode showed 0.00 s. | A new track starts at zero. Returning to the original track restores its delay, including after reopening. See [track activation](../../Sources/PlayerPresentation/PlayerModel.swift#L768) and `--sync-test`. |
| Move to the next file while paused, then repeat from actual EOF | The new file loaded but stayed paused at 0 in both cases. | Start playback after the requested file has loaded. A late EOF from the previous file must not pause the new one. See [fileLoaded](../../Sources/PlayerPresentation/PlayerModel.swift#L656) and `--next-file-keys-test`. |
| Leave at 9 s of 12.021 s and come back | Resumed at 9 s. | Restart at zero with the watched state retained. [PlaybackRecord](../../Sources/PlayerCore/PlaybackRecord.swift) suppresses resume in the final five seconds and below one second. Qt uses a one-second end cutoff. |
| Let the clip finish naturally | The slider stopped at 99.825%, with position 12.000 and duration 12.021. | Pin the time and slider to the duration at true EOF. A pause near the end must remain a pause. See [sampling](../../Sources/PlayerPresentation/PlayerModel.swift#L1290) and `--completion-test`. |
| Open a seven-second M4A and click PiP | PiP was enabled and entered compact mode. | Require a video track. Loading audio while in PiP must restore the main window. See [PiP](../../Sources/Player/PictureInPicture.swift#L24) and `--pip-test`. |

The existing test for changing episodes checks the file, video pixels, delays and button state. It can pass with the new episode paused. A replacement check should require that the **new file's clock advances**. Likewise, test a held drag separately from a click and test a second track separately from a second file.

## What already works

[Player.qml](Player.qml), [Timeline.qml](Timeline.qml), [Tools.qml](Tools.qml), [Playback.cpp](Playback.cpp) and [VideoSurface.cpp](VideoSurface.cpp) provide local playback, a responsive default rail, play/pause, volume and mute memory, skips, click seeking, live thumbnail previews, track menus, basic timing adjustments, folder navigation, a compact window and fullscreen. [FeedbackCard.qml](FeedbackCard.qml) covers the recent play, pause, volume, seek, track, timing and file feedback work. Keep outside-click dismissal for Episodes as requested for the prototype.

The following inventory compares source paths and Swift test expectations. **Partial** means there is a working subset. **Missing** means no corresponding implementation was found in this Qt target. **Verify** marks behavior that depends on a desktop, device or runtime measurement. The existing Linux GTK app is a separate implementation and does not count as Qt coverage.

## Playback and navigation

| State | Gap and acceptance check | Swift reference |
| --- | --- | --- |
| Partial | Opening and errors. Route picker, CLI, drops and desktop Open With through the same validation. Preserve playback on invalid input, filter unreadable/unsupported files, recognize dropped subtitle files including frame-based `.sub`, and provide drop highlighting and dismissible messages. Qt currently treats a dropped `.sub` as media. | [open](../../Sources/PlayerPresentation/PlayerModel.swift#L609), [ContentView](../../Sources/Player/ContentView.swift#L158), [MacEnvironment](../../Sources/Player/MacEnvironment.swift) |
| Partial | Separate loaded, duration-known and video-present states. Qt gates most controls on positive duration. Verify duration-less media, audio-only behavior, load failure, quick replacements and obsolete callbacks. | [PlayerModel](../../Sources/PlayerPresentation/PlayerModel.swift), [model tests](../../Tests/PlayerPresentationTests/PlayerModelTests.swift) |
| Partial | Timeline previews. Qt requests a single image of at most 192×108 per whole second. Match the selected stream, draft then precise high-resolution frame, adjacent prefetch, final frame, subsecond clips, chapter/segment labels, and time-only mode when disabled or audio-only. Test pointer exit, window movement and cancelled work. | [preview decoder](../../Sources/Player/TimelinePreview.swift), [slider](../../Sources/Player/PlaybackSlider.swift), `--preview-test` |
| Missing | Jump to Time with fractional input, chapter list/current chapter, next/previous chapter, chapter detail on seeks, and frame stepping in both directions while paused. | [JumpToTimeView](../../Sources/Player/JumpToTimeView.swift), [navigation](../../Sources/PlayerPresentation/PlayerModel.swift#L835), `--features-test` |
| Partial | Episodes. Keep natural order and current row. Add search, refresh, scroll to current episode, watched/progress rows even outside recent history, loading/error states and an animated side pane that shares space with subtitle timing. Refresh the queue before navigation so added and removed files are handled. | [EpisodeSidebar](../../Sources/Player/EpisodeSidebar.swift), [FolderQueue](../../Sources/PlayerCore/FolderQueue.swift), `--episodes-test`, `--folder-test` |
| Missing | Completion policy. Ask by default, allow Load next or Back to history with optional memory, support Always, History and Never. Handle N/P within the prompt, reject stale decisions after a seek or switch, resume the destination and avoid wrapping. | [prompt](../../Sources/Player/NextFilePromptView.swift), [finishPlayback](../../Sources/PlayerPresentation/PlayerModel.swift#L810), `--next-file-test` |
| Missing | Intro and outro detection. Match nearby and remembered episodes using audio fingerprints, account for audio delay, cancel stale analysis, cache within a budget, draw dashed ranges, skip manually in all modes, dismiss/restore each type and auto-skip at most once while playing. Preserve scenes after the outro. | [IntroAnalysis](../../Sources/PlayerCore/IntroAnalysis.swift), [fingerprint library](../../Sources/PlayerCore/IntroFingerprintLibrary.swift), [skip button](../../Sources/Player/EpisodeSkipButton.swift), `--intro-test` |

## Saved state and home

| State | Gap and acceptance check | Swift reference |
| --- | --- | --- |
| Partial | Resume. Qt hashes the canonical path and stores a number in QSettings on pause, file switch and quit. Add periodic saves during playback, saves on settled paused seeks, protection against erasing previous progress below 1%, durable watched state, and identity across renames, moves and read-only volumes. | [save](../../Sources/PlayerPresentation/PlayerModel.swift#L1321), [RecordStore](../../Sources/PlayerCore/RecordStore.swift) |
| Missing | History home. Group the 50 most recent files by folder with stills, recency, chapter, bookmark count and progress. Continue the last file or offer the next after completion. Support word search, See Files including unplayed media, unavailable volumes, reveal, and removal by file, folder or all without deleting progress or media. Return home in fullscreen too. | [HistoryView](../../Sources/Player/HistoryView.swift), [history store](../../Sources/PlayerCore/PlaybackHistory.swift), `--history-test`, `--fullscreen-history-test` |
| Missing | Persistent bookmarks. Add at the playhead or typed time, derive optional labels from subtitles/chapters, handle duplicates, edit, navigate, remove and undo. Include timeline markers and context menus, history jumps and export between surrounding bookmarks. Bookmark removal undo is session-limited. | [Bookmarks](../../Sources/PlayerCore/Bookmarks.swift), [record schema](../../Sources/PlayerCore/PlaybackRecord.swift), `--bookmarks-test` |
| Missing | Migration. Read copies of local records first, then current and legacy file attributes. Preserve opaque history file references, timeline bookmarks, external subtitle paths, timing, user themes, controller options and preferences. Test old versions, interrupted imports, missing drives, repeated imports and rollback. Never clear the original stores as part of a trial. | [RecordStore](../../Sources/PlayerCore/RecordStore.swift), [LegacyIdentityMigration](../../Sources/Player/LegacyIdentityMigration.swift), [preferences](../../Sources/Player/PlayerPreferences.swift) |

## Tracks, subtitle tools and export

| State | Gap and acceptance check | Swift reference |
| --- | --- | --- |
| Partial | Audio and subtitles. Persist selection, delay, offset, drift, scoped shifts and external files per media and track. Restore before resuming, including overlapping cues. For new files, match language and type across reordered tracks, distinguish commentary, description, forced and SDH, remember Off, and keep explicit choices ahead of learned defaults. | [TrackPreferences](../../Sources/PlayerCore/TrackPreferences.swift), [fileLoaded](../../Sources/PlayerPresentation/PlayerModel.swift#L659), `--track-preferences-test`, `--sync-test` |
| Missing | Subtitle timing pane. Decode embedded and external text, handle legacy encodings and frame-based subtitles, search partial words in any order, distinguish selected from current lines, follow through gaps, and pause following during browsing. Match one line or use two points for drift. | [transcript](../../Sources/Player/SubtitleTranscriptView.swift), [cue index](../../Sources/PlayerCore/TranscriptCueIndex.swift), `--transcript-test` |
| Missing | Visual subtitle sync. Cache the selected audio waveform with delay, pan and zoom around the pointer, scrub, snap, shift all or following cues, cancel or undo. Prevent stale work and ensure corrections survive track changes and reopening. | [visual timeline](../../Sources/Player/VisualSubtitleTimeline.swift), [waveform](../../Sources/Player/SubtitleWaveformProvider.swift), `--visual-sync-test` |
| Missing | Export retimed SRT or styled ASS/SSA, including drift and karaoke timing. Leave the source untouched and support timing adjustments for image subtitles without promising text extraction. | [subtitle export](../../Sources/PlayerPresentation/SubtitleFileExport.swift), [ASS export](../../Sources/PlayerCore/ASSExport.swift), `--features-test` |
| Missing | Clip editor. Inline filmstrip, mark in/out, typed times, frame trims, range drag, pan, zoom, preview only the selection, and suppress automatic skips or handoff while editing. | [clip view](../../Sources/Player/ClipExportView.swift), [range timeline](../../Sources/Player/ClipRangeTimeline.swift), `--clip-export-test` |
| Missing | Background clip export. Joined or separate video and audio, video-only or audio-only, optional clipped and retimed SRT, destination selection, collision handling, progress, cancellation, cleanup and reveal. Keep source audio timing independent of playback controls. | [export controller](../../Sources/PlayerPresentation/ClipExportController.swift), [export worker](../../Sources/PlayerCore/ClipExport.swift), [tests](../../Tests/PlayerCoreTests/ClipExportTests.swift) |

## Window behavior, controls and accessibility

| State | Gap and acceptance check | Swift reference |
| --- | --- | --- |
| Partial | Fullscreen. Qt uses 2.2 seconds and keeps the rail visible when paused. Mac uses three seconds, manages cursor visibility, tracks hover, dragging, popovers, sheets and menus, and moves subtitles clear of the measured controls. Match transitions, pointer exit, Reduce Motion and panel interactions. | [FullscreenControls](../../Sources/Player/FullscreenControls.swift#L127), [HUDVisibility](../../Sources/PlayerPresentation/HUDVisibility.swift), `--fullscreen-controls-test` |
| Partial | PiP. Qt resizes the same window to 380×260 with an always-on-top hint. Match the borderless floating presentation, video aspect, limits, saved display and placement, corner snapping, double-click return, audio-only exit and hiding/restoring the main session. Distinguish the explicit Quit button from returning to the player. | [PiP controller](../../Sources/Player/PictureInPicture.swift), [placement](../../Sources/Player/PictureInPicturePlacement.swift), `--pip-test` |
| Partial | PiP controls. Qt keeps a fixed play, timeline and return strip. Add hover visibility, remaining time, skip buttons, mute, volume, segment skip, subtitle clearance and drag-safe controls. Keep feedback visible independently of the controls. | [floating controls](../../Sources/Player/PictureInPicture.swift#L429), [PiP feature checks](../../Sources/Player/PictureInPictureFeaturesSmokeTest.swift) |
| Partial | Window and menus. Qt sets a filename. Add the folder and position, home and fullscreen title rules, fill/restore behavior, app, File, Edit, Playback, View, Window and Help menus, checked/disabled states and shortcut help. Keep typing, modal dialogs, clip and timeline editors from triggering player commands. | [title bar](../../Sources/Player/PlaybackTitlebar.swift), [window](../../Sources/Player/PlayerWindow.swift), [menu and input dispatch](../../Sources/Player/PlayerApp.swift#L193) |
| Partial | Accessibility. Preserve the existing Qt labels. Add spoken time of total, bookmark and segment descriptions, progress values, predictable keyboard focus, settings slider steps and scalable text. Check focus and contrast across palettes. | [slider](../../Sources/Player/PlaybackSlider.swift), [controller tests](../../Sources/Player/ControllerLayoutSmokeTest.swift), [appearance tests](../../Sources/Player/AppearanceSmokeTest.swift) |
| Verify | A hidden Qt scene cannot prove native PiP movement and resize while unfocused, cursor direction and cleanup, cross-desktop floating, fullscreen transitions, keyboard focus or assistive technology. Test each desktop and monitor scale separately. | [pointer tests](../../Sources/Player/PictureInPicturePointerSmokeTest.swift), [Qt handles](PipHandles.qml), [Qt shell](main.cpp) |

### Keyboard coverage

[The Mac shortcut sheet](../../Sources/Player/ShortcutSheet.swift) contains 34 action rows. [Qt shortcut declarations](Player.qml#L195) cover at least one binding for 15 rows. This count measures advertised actions only. A bound shortcut can still exhibit a difference recorded above.

| Explicit Qt counterpart | Mac shortcut rows |
| --- | --- |
| Present, 15 | Play/pause, 10-second seek, 5-second seek, volume, mute, open media, episodes, previous/next file, cycle audio, cycle subtitles, subtitle timing nudge, audio timing nudge, PiP, fullscreen, exit fullscreen/PiP. |
| Missing, 17 | Jump to time, skip intro/outro, frame stepping, chapter navigation, history, reveal file, bookmark current time, bookmark typed time, remove bookmark, bookmark navigation, open subtitle file, timing pane, visual sync, mark clip boundaries, export clip, settings and shortcut help. |
| No explicit binding, 2 | Close window and quit. Verify platform defaults separately, including save-on-close. |

Also check the alternate F7/F8/F9 keys and Control-Command-F in [installKeys](../../Sources/Player/PlayerApp.swift#L303). Test repeated keys, text focus, shifted punctuation on each keyboard layout and the priority of Escape. The Qt smoke test calls the Space handler directly.

## Original settings gap across all seven pages

[SettingsSidebar.swift](../../Sources/Player/SettingsSidebar.swift) is the inventory. Some defaults are hard-coded in the prototype, and Qt saves volume, but users cannot configure the following pages.

| Page | What to bring across |
| --- | --- |
| [Appearance](../../Sources/Player/AppearancePreferencesView.swift) | Mineral, Graphite and Paper, system/light/dark selection, paired accent and background palettes, live preview, custom theme editing, duplicate/delete, reset and legacy colors. Preserve the running app icon treatment where supported. |
| [Controller](../../Sources/Player/ControllerSettingsView.swift) | Live preview using the real layout, inline or stacked rail, sizes, spacing, heights, elapsed/remaining/hidden time, button visibility, responsive overflow and separate layout reset. |
| [Playback](../../Sources/Player/PlayerPreferences.swift#L435) | Remember volume and track choices, clear remembered defaults, completion policy, timeline previews, rendering profile, automatic intro/outro options, fingerprint storage usage, limits, clearing and reset. |
| [Subtitles](../../Sources/Player/PlayerPreferences.swift#L527) | Live font, size, outline, background opacity, vertical position, ASS/SSA override and reset. Preserve styling by default. |
| [Finder](../../Sources/Player/FinderTracking.swift) | Independent last-seen tag/color and percentage comments, preserve unrelated metadata, handle permission failures and recover without blocking local saves. This is a Mac-specific integration. |
| [OpenSubtitles](../../Sources/Player/OpenSubtitlesSettings.swift) | API key and optional account, secure credential storage, rejection/re-login and sign-out, default language and optional save beside media. Add [search and download](../../Sources/Player/SubtitleSearchView.swift) with episode/file matching, pagination, quota, reuse, cancellation and collision-safe copies. |
| [TVmaze](../../Sources/Player/TVmazeSettings.swift) | Keep lookups opt-in. Include posters, stills, episode details, watched and missing episodes, series and cast, manual matches, alternate names, episode ordering, subtitle search enrichment and cache management. Preserve offline fallback and manual choices. |

## Platform services and shipping

| State | Work | Reference |
| --- | --- | --- |
| Missing | Publish play state, title, duration and seek changes to system media controls. Handle play/pause idempotently and disable unavailable next/previous commands. Inhibit display sleep only while video plays, including PiP. Release on pause, EOF, audio-only playback, home and exit. | [NowPlayingSession](../../Sources/PlayerPresentation/NowPlayingSession.swift), [display sleep](../../Sources/Player/PlaybackPowerController.swift), `--media-keys-test`, `--sleep-test` |
| Partial | Qt renders through libmpv with a software fallback. Port Efficient, High Quality and Automatic profiles with AC/battery switching, paused redraw and selective feedback. Compare wakeup coalescing, idle redraws and clock updates on matching devices. | [profiles](../../Sources/PlayerEngine/VideoRenderingQuality.swift), [energy tests](../../Sources/Player/EnergyBehaviorSmokeTest.swift), `--render-test` |
| Missing | OS file associations, reopen events, file-manager reveal, secure credential and legacy identity migration, shutdown and outstanding-work cleanup. Separate shared behavior from OS adapters. | [PlatformEnvironment](../../Sources/PlayerPresentation/PlatformEnvironment.swift), [MacEnvironment](../../Sources/Player/MacEnvironment.swift), [credential store](../../Sources/Player/AppCredentialStore.swift) |
| Missing | About, credits, licenses, version/build display, update discovery, verified download, staged install and restart. Package Qt plugins, mpv and helper binaries, test clean installs and upgrades, automate OS builds, tests and artifact checksums. The existing release pipeline targets the Swift and GTK products. | [About](../../Sources/Player/AboutPlayerView.swift), [updater](../../Sources/Player/PlayerUpdate.swift), [installer](../../Sources/Player/UpdateInstaller.swift), [release workflow](../../.github/workflows/release.yml) |
| Verify | Measure launch, seek and preview latency, frame cadence, dropped frames, idle wakeups, CPU/GPU load and hardware decoding against the existing app. The VM software paths cannot establish physical PC performance or battery life. | [render tests](../../Sources/Player/RenderSmokeTest.swift), [benchmark](../../Sources/Player/EnergyBenchmark.swift), [tested renderers](README.md#tested-on-december-12-2026) |

## Original recommended order

1. **Stabilize the playback session.** Turn the seven reproductions into Qt regressions. Start with the paused handoff, seek target and held scrub, then completion, audio-only PiP and track changes. Include fresh and already-open files. Run the same cases on all three desktops.
2. **Protect saved work.** Build a read-only compatibility test using copied records, settings and history, then implement per-file and per-track persistence. Compare progress, selections and bookmarks before and after moves and a second import. Establish this before letting Qt write to any shipping store.
3. **Complete the everyday viewing loop.** Home → Continue Watching → Episodes → next-file prompt → history. Add chapter and time navigation, bookmarks, settings, window controls, PiP and fullscreen behavior. Use the same action handling for buttons, shortcuts and remote commands.
4. **Port the specialist workflows.** Move subtitle editing and export, skip detection, clip export and online integrations behind the same media-session and cancellation rules. Compare outputs on shared fixtures.
5. **Qualify each desktop for release.** Start the platform and packaging checks early. Require clean-machine launch, upgrade and rollback, accessibility and measured rendering evidence before replacing the existing apps. Record platform exceptions in the milestone.

## Evidence and limits

I checked the [menu and smoke dispatch](../../Sources/Player/PlayerApp.swift), [model](../../Sources/PlayerPresentation/PlayerModel.swift), [guide](../../docs/guide.md), settings, platform services, engine, persistence and release paths against the isolated Qt target. The current Mac implementation and its tests take precedence over older descriptions. For example, bookmarks are now persisted with each file.

On the audit host, the unmodified Qt smoke suite passed 61 checks. The following 12 Swift suites passed 412 Boolean checks on clean synthetic fixtures with `--headless`. The counts describe different suites and cannot be divided to estimate parity. Other references in the tables were inspected in source. The temporary probes are separate from the passing Qt suite.

| Swift suite | Checks | Swift suite | Checks |
| --- | ---: | --- | ---: |
| `--seek-test` | 18 | `--completion-test` | 8 |
| `--next-file-keys-test` | 18 | `--episodes-test` | 24 |
| `--track-preferences-test` | 20 | `--sync-test` | 11 |
| `--history-test` | 28 | `--bookmarks-test` | 42 |
| `--preview-test` | 32 | `--pip-test` | 122 |
| `--media-keys-test` | 38 | `--fullscreen-controls-test` | 51 |

Use a freshly generated [fixture](../../scripts/prepare-smoke-tests.sh) for the [Swift harness](../../scripts/smoke-test.sh). An initial run used a previously played test file that carried a playback attribute. Track preferences, history and sync failed on those copies. All three passed after isolating the input from prior playback metadata. That is also a useful migration case.

The new probes ran headlessly on macOS only. This audit did not change playback code, write to the user's media, replace an installed app, or qualify native window-manager behavior.
