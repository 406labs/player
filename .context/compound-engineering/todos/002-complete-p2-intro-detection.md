---
status: complete
priority: p2
issue_id: "002"
tags: [playback, intros, detection, ux]
dependencies: []
---

# Detect episode intros and offer Skip Intro

## Problem Statement

Watching shows and anime repeatedly requires locating and skipping opening sequences. The user cites approximately 30–35 seconds for Suits and over a minute for anime. Intro positions and lengths must be determined per episode rather than assumed from those examples.

## Findings

- PlayerModel.fileLoaded reads chapter titles and start times; chapter ends must be inferred and validated.
- FolderQueue lists adjacent local media, including audio files, without identifying shows or seasons. Sharing a folder is insufficient evidence that files belong together.
- SubtitleWaveformProvider demonstrates background FFmpeg decoding and cancellation. Its amplitude waveform is not an audio fingerprint implementation.
- PlaybackRecord persists playback and track settings, but has no intro markers or detection provenance.
- No existing intro feature task was found in the local todo directories or the Tasker search.

## Proposed Solutions

### 1. Chapters and manual marking only

Recognize explicit intro chapter names with valid boundaries; allow marking and correcting start/end times. Small-to-medium effort, lower technical risk, but does not meet automatic detection needs for unchaptered files.

### 2. Chapters plus audio matching (approved)

Use valid explicit intro chapters first. Otherwise compare audio fingerprints across confidently grouped local episodes, allowing different intro positions. Offer manual per-file markers and corrections when no confident match exists. Medium-to-large effort; episode grouping, matching accuracy, boundary precision, and fingerprint dependency integration need validation.

## Recommended Action

Current scope, revised by the user after testing: fully automatic detection only. Continue through additional same-season episodes when the nearest candidates lack openings. No episode picker, manual timing editor, or setup dialog. Retain Skip Intro, timeline markers, and reversible dismissal. Earlier manual-workflow entries below are historical and superseded.

Later scope addition: automatically detect outros too, with independent Skip Outro/dismissal actions. Render both segment ranges as dashes instead of colored fills or boxes.

Approved: pursue option 2 at P2 because it improves the user's frequent viewing workflow. Begin with a bounded feasibility pass on representative local episodes before committing to the detector design. Measure detected start/end errors and false positives against manually labeled examples; establish acceptance thresholds before implementation.

First release scope:
- Background local analysis with bounded concurrency and cancellation; cache results by media identity and relevant audio track.
- Conservative automatic episode grouping; do not compare arbitrary neighbors or require manual grouping.
- Skip Intro button and keyboard-accessible action during a valid intro interval, including fullscreen and PiP.
- Dismissal of incorrect detections, with a one-click restore action; no manual timing correction or selection workflow.
- Persist results across launches without modifying source video files or losing existing playback records.

Defer automatic skipping, credits/recaps, online timestamp services, and learning reusable fingerprints from manually marked intros. These can build on validated detection later.

## Acceptance Criteria

- [x] Detect variable intro positions and durations in live-action and anime samples. See the validation log for measured boundaries and the limits of this small sample; changed/absent themes are synthetic negative cases.
- [x] Valid explicit intro chapters work without a sibling episode; generic chapter labels alone do not establish an intro.
- [x] Missing siblings, uncertain grouping, ambiguous matches, or unavailable fingerprint tooling leave playback usable and do not invent a skip range.
- [x] Short recurring publisher logos and ambiguous repeated footage are covered as negative cases.
- [x] Skip Intro appears only within the validated interval and seeks to its end; dismissal persists across launches and can be undone.
- [x] Handle switching files/tracks during analysis, changed media files, cached results, and older playback records safely.
- [x] Analysis does not block opening, seeking, or playback; document measured resource use and scan time.
- [x] Verify matching, persistence, cancellation, and skip behavior headlessly; do not use real-pointer tests.

## Technical Details

Likely integration points: Sources/Player/PlayerModel.swift, Sources/Player/ContentView.swift, Sources/Player/PictureInPicture.swift, Sources/PlayerCore/FolderQueue.swift, Sources/PlayerCore/PlaybackRecord.swift, and a dedicated detection service/cache. Confirm the fingerprint backend and its availability during the feasibility pass.

## Resources

- Prior conversation: local intro detection for Suits and anime.
- Reference implementation to evaluate: https://github.com/intro-skipper/intro-skipper

## Work Log

### 2026-11-19 — Initial triage draft

Inspected chapter loading, folder discovery, audio decoding, and playback persistence. Prepared proposed scope, alternatives, risks, and acceptance criteria. No implementation changes. Priority and scope remain proposed until the user decides.

### 2026-11-19 — Triage approved

The user approved the original local chapter-and-audio-matching approach. Removed the external-provider investigation and timestamp-lookup alternative at the user's request. Marked P2 ready for implementation with the original first-release scope and deferred features retained. Implementation has not started.

### 2026-11-19 — Implementation and validation complete

Implemented explicit chapter recognition, conservative same-season grouping, local Chromaprint matching with agreement from two other episodes, identity/track-aware caching, cancellation and timeouts, and manual corrections/dismissals. Added Skip Intro in normal playback, fullscreen, and PiP; `I` skips and `⌘I` opens the editor. Original videos and playback-record schema remain untouched. Installed optional Chromaprint tooling locally.

Validation target chosen during implementation: within three seconds of known generated-audio boundaries. Generated AAC fixtures with 90-second openings at different offsets meet that target. Synthetic cases reject short logos, silence, different/absent themes, truncated matches, insufficient references, and multiple repeated segments. A single unrelated segment repeated across three episodes can still resemble an intro; this is audio similarity, not semantic classification.

Real sample results, with boundary contact sheets inspected at two-second spacing:

| Episode | Detected range | Length | Uncached scan |
| --- | --- | --- | --- |
| Suits S04E01 | 446.395–477.224 s | 30.83 s | 4.8 s |
| The Walking Dead S11E01 | 577.262–622.329 s | 45.07 s | 6.54 s |
| Solo Leveling S01E06 | 170.052–259.319 s | 89.27 s | 5.02 s |

These ranges align with the sampled opening transitions to roughly the three-second target. This is a small spot check, not a measured general accuracy rate; real changed/absent-opening episodes were not labeled and evaluated. Broader episode coverage remains useful follow-up validation.

For a 15-minute Solo Leveling audio window, measured subprocess maximum RSS was 25.9 MiB for FFmpeg (0.72 s elapsed) and 12.3 MiB for fpcalc (0.13 s). These are individual subprocess measurements, not whole-app peak memory. Analysis runs serially off the UI thread, with one temporary mono PCM window at a time and bounded process lifetime.

Final validation: 76 tests in 16 suites passed; all 17 headless intro playback checks passed, including pause-preserving skipping, chapter/manual precedence, track changes, persistence, dismissal/reset, editor rendering, fullscreen/PiP state, and hidden-window operation. The release build and diff whitespace check passed. Optional cache-write failure was tested to leave detection usable. Manual source review covered correctness, testing, maintainability, performance, and reliability; the independent ce-code-review workflow was unavailable under the supplied main-thread-only instructions, so no independent review is claimed.

Installed the signed release bundle at `/Applications/Player.app`, verified its binary hash against the build, and preserved the running app process. The user must reopen Player to load the new build. Changes remain local on `codex/intro-detection`; no commit or push was requested.

### 2026-11-19 — Additional animated-show samples

The user copied more shows into Movies. Ran uncached audio detection against their first audio tracks with automatic reference selection, and visually inspected successful boundaries at two-second spacing:

| File label | Detected range | Length | Scan |
| --- | --- | --- | --- |
| Kiznaiver S01E03 | 100.100–188.995 s | 88.90 s | 5.15 s |
| Solo Leveling S02E02 | 25.071–114.586 s | 89.51 s | 3.70 s |
| Cyberpunk Edgerunners S02E03 | 61.595–150.986 s | 89.39 s | 4.72 s |
| Avatar Seven Havens S01E06 | 132.414–164.729 s | 32.31 s | 7.95 s |

Kiznaiver's embedded OP chapter is 99.016–188.980 s, giving audio errors of +1.084 s at the start and +0.015 s at the end. Its separate cold-open chapter is named Intro, so the chapter detector correctly treats those two labels as ambiguous and falls back to audio.

Cyberpunk initially returned no match because alternate offsets also matched repeated musical phrases inside the full opening, yielding nested candidates. Added a regression that first failed with three candidates, then removed shorter candidates contained within a longer verified interval (three-second boundary tolerance). The regression also verifies that a separate repeated scene still causes ambiguity. Cyberpunk then matched its full opening.

Avatar S01E03 returned no confident result: only one of its three automatically selected references produced a qualifying match. Kept the two-reference requirement; manual marking or choosing different references remains available. Episode 6 matched normally. No global accuracy claim is inferred from these samples.

The expanded full suite passed 77 tests in 16 suites, and all 17 headless playback checks passed. Rebuilt and installed the signed app, verified the installed binary matches the build, and preserved the existing playback process. No source media was changed; validation used temporary caches.

### 2026-11-19 — Timeline markers and Avatar reference diagnosis

Added an orange intro range with contrasting start/end ticks to the shared native playback slider, wired to the audio-delay-adjusted interval in normal playback, fullscreen, and PiP. Markers remain visible after playback passes them, and clear/update with dismissal/correction. Hover previews label intro times; the slider tooltip and accessibility help expose the range. Volume and settings sliders have no intro interval.

Inspected an offscreen rendering of the actual slider cell before, inside, and after the intro, plus the miniature PiP size and bookmark coexistence. All 17 headless intro playback checks passed, the release build and whitespace checks passed, and the signed build was installed without stopping the running session.

Avatar S01E03's automatic references are E02, E04, and E01; only E04 yields a qualifying opening match. A direct comparison with E04 and E06 produces consensus at 37.452–69.643 s. This confirms a limitation of selecting only the three nearest episodes, not unreadable media. The existing Choose Episodes control can use E04 and E06. Automatic selection was not expanded in this UI change.

### 2026-11-19 — Automatic-only workflow

The user confirmed Avatar episodes 1 and 2 have no intro and rejected manual episode selection/timing setup. Removed the intro editor, episode picker, manual marking action, and ⌘I menu/shortcut. Legacy manual records remain decodable but no longer override automatic detection. Retained automatic chapter recognition, audio matching, Skip Intro, timeline markers, and reversible dismissal.

Candidate discovery now returns distinct same-season episodes in nearest-first order. Analysis continues past nonmatching/unreadable episodes until two references agree, or the season/time budget is exhausted. Removed the three-candidate cap and the subsequent alphabetical reorder. Decoding remains serial and cancellable, with a two-minute overall budget and per-process termination limits. Cached results retain only supporting references, and later episodes are not decoded after consensus.

Added an integration regression with two nearby episodes lacking openings, an unreadable episode, and matching openings in later episodes; it verifies detection, supporting cache identities, and early stopping. The full suite passed 78 tests in 16 suites, including an uncached automatic scan of the actual Avatar S01E03 file: 37.452–69.643 s in 10.19 s. All 15 updated headless intro playback checks passed, including removal of manual setup, dismissal/restore menu actions, track changes, fullscreen/PiP, and pause-preserving skipping.

Actual Avatar S01E01 and S01E02 were also checked as user-confirmed absent-intro cases. Both correctly returned no confident match after scanning the available season (26.49 s and 27.04 s, uncached). Updated the signed installed app and verified its binary matches the build; the existing playback process was left running. Changes remain local and uncommitted.

### 2026-11-19 — Accent-independent intro outline

Replaced the orange fill and boundary ticks with a contrasting rounded box around the intro segment, as requested. The normal accent-colored playback fill remains visible inside the box. A background-colored under-stroke separates the outline from the track; the outline follows the light/dark appearance and applies to the shared fullscreen/PiP timeline. Visually checked offscreen native rendering with an orange accent, before/during/after the intro, bookmarks, and the miniature slider in both light and dark appearances.

All 15 headless intro checks and the release build passed. Installed the signed build and verified its binary hash, preserving the running playback process.

### 2026-11-19 — Dashed segments and automatic outros

Replaced the box with gaps cut into the actual track, retaining normal played/unplayed colors. Both intro and outro ranges use the pattern; overlapping ranges are merged before clipping, and the thumb/bookmarks remain uncut. Verified native offscreen rendering in light/dark appearances and at PiP size. Hover previews/accessibility descriptions identify the segment kind.

Reused chapter recognition, conservative grouping, progressive reference search, fingerprint matching, cancellation, and caching for outros. Outro scans cover the last ten minutes, bounded to the second half, and look for 20–300-second repeated audio. Intro and outro analyses share a serial queue; their results, fingerprints, dismissals, and cancellation generations remain separate. Explicit ending chapters use the next chapter as the end, or EOF for a final credits chapter. Audio matching can accept EOF only when both fingerprint tails reach their physical file ends; a shorter audio track or a truncated comparison cannot establish that boundary.

Added Skip Outro with O, contextual dismissal, and a restore menu action, including fullscreen/PiP. Skipping seeks to the detected end, without explicitly jumping to the next episode. Generated audio and app fixtures verify preservation of following scenes. Repeated audio cannot semantically distinguish an ending song continuing over a title card, so boundaries remain similarity-based.

An EOF audio fixture exposed unreliable first matching words preceding the true song. Required eight consecutive close fingerprints to anchor match boundaries; generated terminal/nonterminal endings now meet the three-second target. Existing intro regressions still pass, including an actual Suits sample (446.891–476.357 s).

Real uncached audio-only outro checks:

| Episode | Detected range | Scan |
| --- | --- | --- |
| Kiznaiver S01E03 | 1335.537–1425.547 s | 3.11 s |
| Solo Leveling S01E06 | 1325.808–1420.108 s (EOF) | 2.75 s |
| The Walking Dead S11E01 | 3337.173–3373.035 s (EOF) | 2.83 s |

Inspected boundary contact sheets at two-second spacing. Kiznaiver's ED chapter is 1335.000–1424.965 s; the matched range ends near the start of its next-episode preview. Solo Leveling's ending continues through the final title card. Walking Dead's final credits and production logos reach EOF. These remain spot checks, not a general accuracy-rate claim.

Validation: 81 tests in 16 suites and 25 headless app checks passed. New checks cover terminal endings, rejected incomplete tails/audio ending before video, tail-window offsets across episodes of different lengths, separate caches/dismissals, post-credit scenes, the O shortcut, and PiP skipping. The release build and whitespace check passed.

Installed the signed bundle, verified its executable hash against the build, and left the existing playback process running. Changes remain local and uncommitted.

### 2026-11-19 — Accepted for commit

The user chose to keep the dashed segments unchanged and requested a local commit of the completed intro/outro feature. No additional timeline labels were implemented.

### 2026-11-20 — Suits S04E09 language-metadata mismatch

Investigated a missing intro match in the real S04E09 file. It has one English-tagged audio track; all other episodes in the season folder have a single track with missing/undefined language metadata. The reference selector rejected them when the request specified English. Verified no saved dismissal or detection existed. The former real-file test omitted the language, which incorrectly allowed that test to pass while the actual app failed.

Allow a sole reference audio track with missing/undefined language metadata, while still rejecting explicitly different languages and ambiguous untagged multi-track references. Two matching reference episodes remain required. Updated the real-file test to pass its probed language, and added a generated-audio regression that reproduced the failure before the fix and verifies those exclusions after it.

The full suite passed 82 tests in 16 suites. The actual English-tagged S04E09 request now detects 400.091–429.681 s (6:40–7:10), with boundary frames visually checked at two-second spacing. No source media or existing user cache entries were modified during diagnosis.

All 25 headless playback checks passed. Installed the signed release build, verified its executable hash, and preserved the running playback process. The fix is uncommitted; pre-existing next-file keyboard changes were left intact.

### 2026-11-20 — Persistent fingerprints for standalone episodes

Added a versioned local library under `Player/Intros/Library-v1`, retaining bounded fingerprints and episode/audio metadata independently of the source media. Each recognized episode contributes an observation even when no match exists; chaptered episodes also capture fingerprints while keeping their immediate chapter markers. Searches try remembered episodes first, then live neighbors. No manual episode selection, drive scan, or source-media modification is required. Older raw caches lack sufficient grouping/audio metadata for blind migration; opening/analyzing episodes starts populating the library.

Keep separate observations across opening/ending changes. The current episode must match two distinct other episodes before an audio marker appears; first and second appearances of an unknown theme stay unmarked. Rewatching/copying the same episode cannot add votes, and identical fingerprint windows under different episode numbers are excluded. Show/season and audio-track compatibility remain conservative. Current-folder replacements supersede old observations; disconnected/missing source paths do not invalidate retained fingerprints. Dismissal withdraws that episode's observation for the selected segment kind.

Validation: the full 83-test suite passed, including Suits S04E09 with its actual English-tagged audio. A subsequent additional targeted test passed for chapter-only capture feeding a later standalone match, and for withdrawing dismissed evidence (84 tests total across these runs). The standalone regression covers both intros and outros, fresh service/store instances between downloads, deletion of every source video, two themes followed by a return to the old theme, duplicate copies, and show/season separation.

Real offline diagnostic: hardlinked Suits E01, E02, and E09 into separate temporary download folders one at a time, with zero sibling candidates. Removed each temporary link after analysis; original media was untouched. E01/E02 stayed unmarked. E09 matched 400.957–429.681 s in 1.97 seconds using only retained fingerprints whose recorded source paths no longer existed. Logs: `/tmp/player-library-offline/result.log`, `/tmp/player-library-full.log`, `/tmp/player-library-capture.log`.

All 25 headless intro/outro playback checks passed (`./scripts/smoke-test.sh --intro-test --headless`), including chapter display, independent dismissal/restore, skipping, and PiP. Release build and `git diff --check` passed. Installed the signed bundle, verified its executable SHA-256 matches the build, and preserved the running playback process. Changes remain uncommitted; pre-existing next-file keyboard edits remain intact.

### 2026-11-20 — Storage settings and optional automatic skipping

Added Settings → Playback → Intros and outros with independent automatic intro/outro skipping (both off by default), fingerprint storage limits of 25/50/100/250/500/1,000 MB or Don't save, current usage, and Clear stored fingerprints. Default budget is 100 MB. Preference persistence and Restore playback defaults cover the new options.

The budget covers retained observations plus expendable analysis caches/results, with explicit dismissals and legacy manual overrides excluded from eviction and clearing. Maintenance runs in the background; each cache write enforces the budget. Raw caches are evicted first, then older unconfirmed observations, then older confirmed observations. Binary property lists reduce new library storage; legacy JSON stays readable and is replaced on reuse. Saving a library observation removes its duplicate raw fingerprint cache. Zero storage continues to permit local-file matching without retaining evidence for future episodes. No automatic drive backfill was added.

Auto-skip checks the existing detected/chapter interval only during active playback after seeks settle. It skips each kind at most once per media session; seeking back after an automatic or manual skip lets the user watch it. Pause/scrubbing and dismissal prevent automatic skipping. Audio-delay adjustment, conservative matching thresholds, and outro end boundaries remain in effect. Source videos and following scenes are preserved.

Validation: 87 tests in 17 suites passed, including new budget enforcement, zero-storage matching, legacy JSON migration, duplicate removal, priority eviction, and dismissal preservation. All 37 headless intro/outro checks passed, covering independent settings persistence/reset, pause safety, active playback skipping, seeking back without repeat skipping, dismissal/restore, following scenes, and existing fullscreen/PiP behavior. Inspected the offscreen Settings capture at `/tmp/player-episode-settings.png`; controls and help text fit the existing Playback page. Logs: `/tmp/player-segment-settings-full.log` and `/tmp/player-segment-settings-smoke.log`.

Installed the signed release and verified its executable hash matches `dist/Player.app`, preserving the existing playback process. Changes remain uncommitted. Pre-existing next-file keyboard edits remain intact.

### 2026-11-20 — Least-recently-used eviction and shorter Settings copy

Replaced category/confirmation priority with LRU across retained fingerprints, raw fingerprint caches, and detection records. Cache writes and usable reads refresh persistent file timestamps. Reference fingerprints are touched when actually considered for matching, after audio compatibility and duplicate checks; passive enumeration, usage inspection, and budget enforcement do not refresh them. Invalid detection records do not become recent merely because they were inspected. Explicit dismissals/manual overrides remain outside eviction and clearing. Removed the unused confirmation-priority metadata and associated snapshot rewrites; legacy records still decode.

Shortened the automatic-skip and storage explanations in Settings, removing drive-specific wording. The storage explanation now states that fingerprints recognize intros/outros and least recently used data is removed when full.

Validation: 22 focused cache/detection/analysis tests passed across the targeted runs, including persistent LRU ordering, reference-use refresh, raw fingerprint/detection hits, invalid-detection non-refresh, budget/zero-storage enforcement, dismissal preservation, migration, and existing standalone/theme regressions. All 37 headless playback checks passed. Inspected the updated offscreen Settings image. Storage maintenance now inspects library file metadata without reading fingerprint payloads; all five cache tests passed again after that cleanup. Logs: `/tmp/player-lru-tests.log`, `/tmp/player-lru-hits.log`, `/tmp/player-lru-final-cache.log`, `/tmp/player-lru-smoke.log`.

Final release build and whitespace checks passed. Installed the signed bundle, verified its executable hash against the build, and preserved the running playback process. Changes remain uncommitted.

### 2026-11-20 — Related Settings links

Replaced Playback's menu hint with an inline link to Appearance → Controller, following the user's clarification. Added reciprocal hint links between Subtitles and Integrations → OpenSubtitles. Links update the existing Settings view's selected category/subpage without opening another window or browser. Appearance's initial subpage is now state-backed so the Controller destination is explicit.

Validation: all 73 existing Settings checks passed headlessly on the final build; inspected updated Playback and Subtitles captures. Build and whitespace checks passed. Installed the signed bundle and verified its executable hash, preserving the current playback process. Log: `/tmp/player-settings-links-final.log`. No new tests were added for these small navigation/copy changes; changes remain uncommitted.

### 2026-11-20 — Apothecary diagnosis and filename-independent matching

Inspected the two Apothecary files directly in Movies. Both are 1440.043 seconds, have one Japanese AAC track, and have no chapter markers. They are different recordings: full-episode fingerprints disagree through the story and agree around the opening/ending. The app cache initially held only the S03E08 file's intro/outro observations. The other file's `S3_Episodio_56` filename was unrecognized. Even after correcting that parsing, two files provide only one reference per target; consensus still requires two independent references.

Following the user's feedback, removed filenames as an eligibility gate instead of relying only on additional parsing patterns. Parsing now only prioritizes candidates. Every nearby video and retained compatible audio fingerprint can be considered, including arbitrary names and different title/season labels. Unknown-name observations persist locally too. Library keys include source paths so multiple unlabelled recordings (or distinct files with the same parsed number) coexist. Legacy JSON/plist library records stay readable. Dismissals remove only the target file's observations. Whole-window similarity rejects copies/re-encodes as extra votes even under unrelated filenames; exact fingerprint deduplication remains in place.

Real-file diagnosis with the updated matching path: each Apothecary file is eligible and can compare with the other. Their pairwise intro match is 1.300–92.176 seconds and outro match is 1335.467–1434.267 seconds. Both correctly remain unmarked without a second matching reference. No confidence thresholds were lowered and no source files or user-cache entries were modified during diagnosis. Logs: `/tmp/player-apothecary/after.log`; diagnostic cache isolated in `/tmp/player-apothecary/cache`. Temporary decoded audio was removed.

Validation: the full suite passed 90 tests in 17 suites. Added one further anonymous-cache coexistence/dismissal regression; all seven targeted cache and chapter-capture checks passed afterward (91 distinct tests covered). Existing weekly-download intro/outro regressions now run with unrecognized filenames, deleted source files, relaunches, and theme changes; changing show/season labels no longer blocks the same audio. Added near-copy/re-encode rejection coverage and real Spanish filename parsing checks. All 37 headless playback checks, the release build, and whitespace checks passed. Installed the signed bundle and verified its executable hash while preserving the running playback process. Changes remain uncommitted. Logs: `/tmp/player-filename-independent-tests.log`, `/tmp/player-filename-cache-tests.log`, `/tmp/player-filename-smoke.log`.

### 2026-11-20 — Strong matches from two episodes

Added a stricter single-reference path for intros and outros. It requires at least 28 seconds of matching audio, mean fingerprint bit distance ≤2, at least 98% of frames within four bits, at least 150 distinct fingerprint words, and at least 15 seconds of fingerprint context outside the match in both windows. The ordinary candidate search must be unambiguous in both directions, and strict/ordinary boundaries must agree within three seconds; a cleaner nested phrase cannot replace a longer weak candidate. Existing boundary anchors, incomplete-tail/EOF checks, compatible audio selection, and whole-recording duplicate rejection remain active. Previously encountered competing candidates block the single-reference path. Weaker matches still require consensus from two distinct references.

Cache records explicitly distinguish a verified strong pair. Only those records may be reused with one reference; legacy one-reference records remain invalid. Dismissed reference recordings invalidate cached results. A retained strong fingerprint still works when its original source file is gone. First appearances of a new theme remain unmarked; a sufficiently strong second appearance can now be detected.

The actual Apothecary pair passes this policy for both openings and endings: approximately 1.300–92.176 and 1335.467–1434.267 seconds. The initial weekly-download regression correctly exposed outdated expectations that all second appearances remain absent; those expectations now allow a validated strong second appearance. Added explicit strong/weak cached matching, re-encoded duplicate exclusion, bidirectional ambiguity, short-logo rejection, and cache-provenance/dismissal coverage.

Final validation: all 94 tests in 17 suites and all 37 headless playback checks passed. A cold-cache diagnostic on both actual Apothecary files returned the intro and outro ranges above, each saved with exactly one reference and explicit strong-pair evidence. Tests also verify offline strong-reference reuse, weak-pair rejection until an independent third recording is available, rejection of a re-encoded weak reference as another vote, and legacy cache restrictions. Logs: `/tmp/player-strong-pair-final-tests.log`, `/tmp/player-strong-pair-smoke.log`, `/tmp/player-apothecary/strong-pair-cold.log`. A temporary async test-helper lifetime issue was fixed before the final passing run. Release build and whitespace checks passed; installed the signed bundle, verified its executable hash, and preserved current playback. Changes remain uncommitted.

### 2026-11-20 — Accepted for commit

The user requested committing the completed work. Saved the separately pending next-file keyboard fix in its own commit after all nine targeted headless checks passed. The fingerprint library, conservative strong-pair matching, LRU budget, automatic-skip preferences, Settings links, regression coverage, and documentation form the feature commit. No push was requested.

### 2026-11-20 — Shared compact fingerprint retention

Implemented full-window retention for unresolved segments and shared, padded segment fingerprints after independent confirmation. A shared record keeps one audio signature, original confirmation evidence, and per-episode timing associations. Future matches reuse it without adding confirmation votes or restoring full windows. New themes remain unresolved until independently confirmed. Learning a theme also compacts older matching observations. Failed/interrupted migrations preserve recoverable windows and retry; LRU and disabled-storage behavior remain covered.

Existing observations migrate without decoding source videos. Confirmed templates preserve physical EOF checks, ambiguity rejection, audio compatibility, and dismissal/replacement invalidation. Migration prioritizes complete matches and preserves recency. Added ten regression tests; all 104 core tests in 18 suites and 45 headless playback checks passed. The installed signed app matches the build; the running playback process was preserved. Earlier shared-I shortcut and paused-boundary fixes remain in the same working tree, uncommitted.

Actual cache migration: 5,103,282 -> 2,035,316 bytes (60.1% reduction). 57 full windows became 7 shared fingerprints totaling 56,787 bytes including associations. 18 unresolved windows remain (824,024 bytes), plus older raw caches/results. All 23 existing detection/override records were preserved byte-for-byte. Migration took about four seconds. Logs: /tmp/player-template-diagnostic/migration-installed.log, /tmp/player-compact-final-tests.log, /tmp/player-compact-final-smoke.log. A temporary pre-migration backup is at /tmp/player-template-diagnostic/cache-backup; other trial cache copies were removed. The current Command Line Tools required explicitly loading its bundled TestingMacros dylib for swift test; no project/toolchain settings were changed.

### 2026-11-20 — The Walking Dead S11E24 intro recognition

Reproduced the pre-compaction miss using the retained full windows. Freshly decoded E24 fingerprints were identical to the saved fingerprint. Its intro aligns with the usual theme, but whole matches exceeded the mean-distance cutoff of six and acceptable fragments disagreed on boundaries. Added a fallback only for already confirmed templates of at least 40 seconds: fixed full-sequence alignment, mean distance <=7.5, >=90% of words within 10 bits, >=95% within 12 bits, matching 5-second edges and every 8-second block, and no competing occurrence. Unknown-theme discovery remains unchanged; terminal outros still require physical audio EOF evidence.

The real episode passed the complete analysis path with a temporary copy of the current cache: intro 164.852426–216.604807 seconds (2:44.85–3:36.60), about 0.8 seconds analysis. Inspected frames at 215 and 217 seconds to check the ending boundary. All 107 core tests in 18 suites (including the real-media check) and 45 headless playback checks passed. Installed the signed build and preserved current playback. Logs and diagnostic scripts are under /tmp/player-twd24; temporary decoded audio was removed. Changes remain uncommitted.
