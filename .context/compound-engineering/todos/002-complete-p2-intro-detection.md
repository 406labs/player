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
