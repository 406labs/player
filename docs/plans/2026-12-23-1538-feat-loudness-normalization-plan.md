---
title: Even Loudness Between Videos - Plan
type: feat
date: 2026-12-23
topic: loudness-normalization
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Even Loudness Between Videos - Plan

## Goal Capsule

- **Objective:** Someone watching a series in Player whose episodes come from different sources can turn on one setting and stop reaching for the volume when the next episode starts, while each episode keeps its own quiet and loud moments.
- **Means:** each video's audio track is measured once in the background with FFmpeg's EBU R128 scanner, and a fixed gain inside the existing equalizer chain, ahead of its limiter, brings it to a common level (KD2, KD5, KTD1, KTD3).
- **Product authority:** issue #191 (`406labs/player`), split from #184 (Night mode), and the decisions below.
- **Execution profile:** one pull request from `feat/loudness-normalization` (branched from `origin/main` at `e3e2f66`) to `main`, closing #191. Work only in the `player-wt/loudness` worktree, with the `player-qt-build-loudness` Docker volume. Recheck open pull requests for #191, and for the files below, before implementing and again before opening the pull request, since Carlos works on the same issue list. On 2026-12-23 no open pull request mentions #191. Open PR #213 (A–B loop, `feat/ab-loop`) edits `src/desktop/Playback.cpp`, `Playback.h`, `Smoke.cpp`, `CMakeLists.txt`, `main.cpp`, `README.md`, `Segments.cpp` and `docs/guide.md`. If it merges first, rebase, then run its loop checks with the switch on (KTD7). If this PR merges first, #213 needs the same check after its rebase.
- **Stop conditions:**
  - stop and ask if the gain can't change in place during playback, so that every ramp step would have to replace the filter chain (audible gaps);
  - stop and ask if `ebur128` is missing from FFmpeg on any CI platform;
  - stop and report if a session-settled decision (KD1, KD3) turns out not to work, rather than working around it.
- **Finishes and ships:** the implementing agent tests on Linux (container: CTest, smoke, and an Xvfb + XTEST check of the Settings switch) and opens the pull request. macOS, Windows ARM and Windows x64 are left to CI; the owner watches the pull request and merges. The owner listens to real episodes from different releases on a desktop.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: after planning, the owner settled Q1 and Q2, which changed R8, R13 and added KD6. The four "Deferred to Planning" questions are resolved in place by KTD2, KTD4, KTD5 and KTD6. The Dependencies line and the cache path in Sources now point at what planning found.

### Summary

An **Even out loudness between videos** switch in **Settings → Audio**, off by default, gives each video a fixed gain that brings its average loudness to a common level. Player measures the next video in the folder while the current one plays, so autoplayed episodes, and the one **Next** opens, start at the right level, and keeps each measurement with the file so it is never repeated.

### Problem Frame

Episodes in one folder often come from different releases, and at the same volume setting one can be much louder or quieter than the last. Today the viewer has to adjust the volume at the start of an episode, which is worst when Player loads the next one on its own. Night mode (#184) narrows the gap between dialogue and effects within a video, but does nothing about the difference between videos.

### Key Decisions

- KD1. **One global switch, for videos only.** Music stays untouched because the level differences between tracks of an album are usually intended. Governs R1, R2. (session-settled: user-directed — chosen over a global switch for video and music, a per-folder switch, and a global switch with per-folder exceptions.)
- KD2. **A fixed gain per video, measured from the whole audio track.** Adjusting on the fly would flatten the dynamics the issue asks to keep and can audibly pump. Governs R3, R4.
- KD3. **Measure the next video ahead of time; settle the first one once its measurement is ready.** Autoplayed episodes start right with no wait, and opening a file never waits for analysis. Governs R5-R7. (session-settled: user-directed — chosen over adjusting on the fly and over measuring before playback starts.)
- KD4. **Measurements are kept per file and audio track.** Rewatching or reopening a file costs nothing. Governs R8, R9.
- KD5. **The correction never changes the viewer's volume setting.** It lives in the audio chain ahead of the existing limiter, like the equalizer, so a raised episode cannot distort. Governs R4, R11.
- KD6. **The next video is always measured, whatever When a video finishes says.** Under Return to history and Never load next, the next video is the one **Next** (N) opens in the folder, so pressing N starts corrected too. Governs R8. (session-settled: user-directed — chosen over measuring the next video only when Player loads it on its own.)

### Requirements

**The setting**

- R1. **Settings → Audio** gains an **Even out loudness between videos** switch, off by default and kept across launches, with a one-line explanation that it applies to videos and measures them in the background.
- R2. When on, it applies to every file with video, including picture in picture and fullscreen. Audio-only files and the mini player are never affected.

**What the viewer hears**

- R3. Each measured video plays with one fixed gain that brings its average loudness to a common reference level; quiet and loud scenes within it keep their difference.
- R4. Raising a quiet video never makes its peaks distort; the existing peak limiter catches them.
- R5. A video whose measurement is ready when it loads starts at its corrected level from the first second.
- R6. A video without a measurement starts at its uncorrected level and moves smoothly to the corrected level once its measurement finishes; the change takes about a second, not a jump.
- R7. Turning the switch on or off during playback applies or removes the correction smoothly, without restarting the file.

**Measuring**

- R8. While a video plays with the switch on, Player measures the current video if it has no measurement, then the next video, under every When a video finishes setting. Under Always load next and Ask every time that is the video Player would load or offer; under Return to history and Never load next it is the video **Next** (N) opens in the folder.
- R9. Measurements are kept per file and audio track and survive launches. Switching to another audio track uses its measurement, or measures it.
- R10. Measuring runs in the background, one file at a time, and stops when the switch is turned off or Player moves to a file that no longer needs it. It never delays opening, seeking or playing.
- R11. Volume, mute, Night mode, the equalizer, the sleep timer fade and the A–B loop behave as before with the correction on.
- R12. A file that cannot be measured (no audio, unreadable, cancelled) plays uncorrected with no error shown.

**Discoverability**

- R13. The desktop guide (`src/desktop/README.md`) describes the switch, that it applies to videos only, that measuring reads the whole file in the background (slower on network drives), and how it differs from Night mode. `docs/guide.md` gets a one-line mention, as the sleep timer and wheel volume did.

### Acceptance Examples

- AE1. **Covers R3, R5, R8.** Given the switch on, Always load next, and episode 2 noticeably louder than episode 1, when episode 1 has played for a few minutes and then ends, then episode 2 starts at about the same perceived loudness as episode 1, from its first second.
- AE2. **Covers R6.** Given the switch on and a never-measured video opened from History, when it starts, then it plays at its normal level and, once measured, moves to the corrected level over about a second.
- AE3. **Covers R2.** Given the switch on, when an album track plays in the mini player, then nothing is measured and its level is unchanged.
- AE4. **Covers R9.** Given a video measured yesterday, when it is reopened today, then it starts corrected with no new measurement.
- AE5. **Covers R7.** Given a video playing corrected, when the switch is turned off in Settings, then the level returns to uncorrected smoothly and playback continues.
- AE6. **Covers R4, R11.** Given a quiet episode raised by the correction with Night mode on and the volume at 100%, when an explosion plays, then it does not distort.

### Scope Boundaries

- Evening out music, ReplayGain tags and album gain.
- A per-folder switch or per-folder exceptions (KD1).
- Choosing the reference level, or a strength control.
- An on-screen indicator of the correction applied.
- Measuring every file in a folder up front; only the current and next videos are measured.
- External audio tracks loaded from a separate file. They play uncorrected (R12), since the measurement reads the video file's own streams.
- Considered and not built:
  - Pruning measurements of files that no longer exist. Each entry is about 100 bytes, and playback records already accumulate the same way. A settings file that grows noticeably would change this.
  - Throttling how fast FFmpeg reads a file. Intro detection already reads neighbouring episodes at full speed with no reported stutter. A report of playback stalling on a network drive while the switch is on would change this.
  - Waiting for intro detection to finish before measuring. Both run single-threaded FFmpeg processes, and nothing shows that two at once hurt playback. The same report would change this.

### Dependencies / Assumptions

- Player already runs FFmpeg in background processes for intro detection and previews, and ships `ffmpeg` beside the app on Windows, macOS and in the AppImage, so measuring needs no new external tool.
- The reference level and the measurement method are set by KTD2 and KTD3.

### Outstanding Questions

**Resolved during planning**

- Reference level and cap: KTD2.
- Measuring queue and priority: KTD4.
- Next video under Ask every time: KTD5.
- Storage and invalidation: KTD6.

**Settled by the owner after planning**

- Q1. Under **Return to history** and **Never load next** nothing autoplays. Should Player measure the next file anyway? Yes: the next video is measured under every policy, and in those two it is the file **N** opens (KD6, R8, KTD5).
- Q2. `docs/guide.md` covers the original Swift and GTK apps and points to `src/desktop/README.md` for Player 1.0. Should the guide get a line too? Yes: the full explanation goes in the README after Equalizer, and the guide gets one line, as the sleep timer (#212) and wheel volume (#150) did (R13, U5).

### Sources / Research

- `src/desktop/AudioEqualizer.cpp:33-46`: the `@equalizer` chain (bands, Night mode `acompressor`, `alimiter`) and where a gain would sit.
- `src/desktop/Playback.cpp:934-938`, `:1253-1255`: `fadeLast` and the chain order with crossfade and sleep-timer fades.
- `src/desktop/Playback.cpp:825`: filters are reset on every load.
- `src/desktop/PlaybackStore.h:29-46`, `src/desktop/PlaybackStore.cpp:432-434`: per-file, per-track remembered values.
- `src/desktop/EpisodeAudio.cpp` and `src/desktop/Segments.cpp`: the background FFmpeg analysis, one file at a time, cancelled on file switch. The Qt app caches it in `signatures-v1` under the cache folder; `Intros/` in `docs/guide.md:92-94` is the Swift app's.
- `src/desktop/AudioPage.qml`: Settings → Audio cards (Visualizer, Crossfade, Equalizer).
- `src/desktop/README.md:172-182`: equalizer and Night mode documentation.
- `docs/plans/2026-12-16-1119-feat-audio-equalizer-plan.md:101-102`, `docs/plans/2026-12-16-1234-feat-audio-crossfade-plan.md:108`: loudness matching was left out of both.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **The gain is a `volume@gain` filter at the head of the `@equalizer` chain.** It sits right after `aformat`, before the bands and Night mode's compressor, so the compressor works on normalized sound in every episode and the limiter still runs last. `AudioEqualizer` owns the gain beside the bands:
  - the chain is installed when the sound is not flat or the gain is not 0 dB;
  - the gain changes in place with `af-command` on `volume@gain`, as the bands do;
  - the gain is part of the written state, so `commit()`, `outputChanged()` and `setVolume()` rewrite it with the chain;
  - a gain back at 0 dB with a flat sound leaves the chain installed until the next `commit()` removes it, which avoids a removal glitch in mid-playback.

  Only the active deck carries a gain. Videos always play on the first deck and never blend, so crossfade decks stay at 0 dB. Governs R3, R4, R11; instantiates KD5.
- KTD2. **Reference −23 LUFS integrated, boosts capped at +10 dB, cuts at −20 dB.** −23 LUFS is the EBU R128 broadcast target, so most TV episodes need little change and boosts usually stay within the headroom the limiter leaves below full volume. The +10 dB cap keeps a near-silent track from sitting in constant limiting. An integrated loudness at or below −70 LUFS, the scanner's absolute gate, counts as no measurable level, and the file plays at 0 dB (R12). Gains are rounded to 0.1 dB. Governs R3, R4, R12.
- KTD3. **One FFmpeg run measures every audio stream of a file with `ebur128`.** The command maps each audio stream through its own `ebur128=framelog=quiet` instance in one `-filter_complex`, with `-vn -sn -dn -threads 1`, and sends the output to the null muxer. Each instance logs a `Summary` with `I: <value> LUFS` under a deterministic `Parsed_ebur128_<n>` name, so the n-th instance maps to the n-th mapped stream (checked with FFmpeg 8.0 on 2026-12-23). The run reads the file once, which is what costs time on a network drive, and it measures the tracks R9 switches to at no extra read. The stream list comes from `ffprobe`, as `EpisodeAudio` already does. A run longer than 15 minutes is killed and counts as failed. Governs R3, R9, R10.
- KTD4. **Measuring has its own queue in a new `Loudness` controller, not the intro-detection queue.** Intro detection cancels everything on each file change, while a measurement of the next episode must survive opening that episode. The controller keeps at most one FFmpeg process, started asynchronously with `QProcess` on the GUI thread, and a short list of wanted files: the current video first, then the next one (R8). It cancels the running process when the switch turns off, when Player returns to History, or when the file being measured leaves the wanted list. Measuring starts about two seconds after a file starts playing, so it never competes with opening it. It runs alongside intro detection and takes no priority over it. Governs R8, R10; instantiates KD3.
- KTD5. **The next video depends on the completion policy.** Under Always load next and Ask every time it is `Playback::autoplayFollowing`'s target: the file the end-of-file scan opens or offers, so both policies measure the file that will actually come next. A sleep timer that loads the next file regardless of the setting follows the same path through `completionPolicy()`. Under Return to history and Never load next it is the file **Next** (N) opens, `episodes[nextIndex]`, which already follows the TVmaze episode order. The target is recomputed when the folder scan, the TVmaze episode order or the policy changes. Governs R8; instantiates KD6.
- KTD6. **Measurements live in their own settings group, keyed by the file identity playback records use.** Each file gets a `loudness/<digest>` entry, where the digest is PlaybackStore's current identity (inode or file index, birth time and volume). The entry maps each FFmpeg stream index to the integrated loudness, or to "no level". It also stores the file size, the modification time and a method version. A size, time or version mismatch makes the entry stale, and the file is measured again. Keeping this out of the playback record means a background result never races the record that `Playback` holds in memory and saves periodically. Failed and cancelled runs store nothing, so they are retried the next time the file is current. PlaybackStore exposes its identity digest for this; the record format does not change. Governs R9, R12; instantiates KD4.
- KTD7. **The gain changes over one second in 0.05 s steps, linear in dB, from a timer in the controller.** The ramp runs when a measurement arrives for the playing file (R6) and when the switch changes (R7). It also runs when a new audio track's measurement arrives after the switch. A file whose measurement is ready at load gets its gain before `AudioEqualizer::begin`, so the existing seek to 0 replaces the buffered sound and the first second is corrected (R5). A track switch with a stored measurement sets the gain at once, since the switch already interrupts the sound (R9). A step that mpv refuses, because a freshly installed chain hasn't received audio yet, is retried on the next tick. Only a gain still refused after the ramp ends rewrites the chain. Seeks that Player doesn't send, such as an A–B loop return from #213, rebuild mpv's filters at their last written values. On `MPV_EVENT_PLAYBACK_RESTART` the active deck therefore commits again when its written gain differs from the current one. Governs R5, R6, R7, R9, R11.
- KTD8. **Installing the chain mid-playback re-places the sleep fade.** When the gain first installs `@equalizer` during playback, mpv appends it after any `@sleepfade`. Playback calls `placeSleepFade()` afterwards, as `setEqualizer()` does. Governs R11.
- KTD9. **The switch is a `Preferences` property saved as `evenLoudness`.** It sits in its own card on the Audio page and is reset with the other playback defaults. `Preferences` passes it to `Playback`, which owns the controller as a member, like `sleep` and `navigation`. Governs R1.

### High-Level Technical Design

How a video gets its gain:

```mermaid
flowchart TB
  A[Video loaded, switch on] --> B{Stored measurement for the selected stream, size and time match?}
  B -- yes --> C[Set gain before AudioEqualizer::begin: corrected from the first second]
  B -- no --> D[Play at 0 dB, put the current file first in the wanted list]
  C --> E[Put the autoplay target second in the wanted list]
  D --> E
  E --> F[About 2 s after playback starts: run FFmpeg on the first wanted file without a measurement]
  F --> G[Store the levels of every stream]
  G --> H{Measured file is the playing one?}
  H -- yes --> I[Ramp to the new gain over 1 s]
  H -- no --> J[Kept for when it opens]
  I --> F
  J --> F
```

Order of the audio chain with the switch on, Night mode on and a sleep fade running:

```text
@equalizer: aformat(dblp) -> volume@gain -> 5 bands -> acompressor (Night mode) -> alimiter
@sleepfade (last)
then mpv's volume
```

### Assumptions

- mpv recreates a lavfi filter graph on every seek, at the values it was last written with. This comes from the existing comments in `AudioEqualizer.h` and `Playback.cpp`, not from mpv's source. KTD7's restart commit covers it either way.
- `ebur128` is built into every FFmpeg the app ships: the AppImage builds FFmpeg from source with default filters, macOS uses Homebrew's and Windows uses MSYS2's. The CTest in U2 runs real FFmpeg on each CI platform and fails if it isn't.
- A 45-minute episode with one AAC track measures in well under a minute on a local disk, since decoding audio alone is fast. A network drive is bound by reading the whole file, video included.

### Constraints

- Don't use `near`, `far`, `min` or `max` as identifiers in new code. They are macros in `windef.h` on Windows. Name the caps by meaning instead (for example `boostCap`, `cutFloor`).

### Sequencing

U1 → U2 → U3 → U4 → U5. The gain stage (U1) and the measurement model (U2) can be built in either order; U3 joins them in Playback, U4 exposes the switch and U5 documents it.

---

## Implementation Units

### U1. Gain stage in the equalizer chain

**Goal:** `AudioEqualizer` can hold a gain ahead of its limiter, change it in place and keep it across rewrites.

**Requirements:** R3, R4, R11; KTD1, KTD7.

**Dependencies:** none.

**Files:**
- `src/desktop/AudioEqualizer.h`
- `src/desktop/AudioEqualizer.cpp`
- `src/desktop/AudioEqualizerTests.cpp` (plays real audio through mpv to a PCM file. It catches level, peak and click errors but not how Playback orders filters.)

**Approach:**
1. Add a gain in dB beside `Sound`, with a setter that sends `af-command` to `volume@gain` when installed. On refusal it reports failure instead of rewriting, so the controller can retry (KTD7).
2. Write `volume@gain` right after `aformat` in `write()`.
3. Make "needs the chain" true when the sound isn't flat or the gain isn't 0, and use it in `begin()`, `setSound()` and `commit()`.
4. Track the written gain so `commit()` and `outputChanged()` rewrite when it differs, and expose whether a commit is pending for KTD7's restart hook.

**Patterns to follow:** the band commands and `written`/`applied` bookkeeping in `AudioEqualizer.cpp`; the PCM capture and `tone()`, `peak()` and `jump()` helpers in `AudioEqualizerTests.cpp`.

**Test scenarios:**
- A flat sound with a +6 dB gain installs the chain, and a 0.1 tone comes out about 6 dB louder.
- A −10 dB gain on a flat sound lowers a tone by 10 dB.
- Covers AE6. A +10 dB gain at volume 100 with Night mode on, on a tone peaking at 0.5, never produces a sample above full scale.
- Twenty steps of 0.5 dB, 50 ms apart, raise the level by 10 dB, with no sample-to-sample jump larger than the tone's own.
- After a gain change in place, `commit()` before a seek keeps the new gain after the seek.
- With the gain back at 0 dB and a flat sound, the chain stays until `commit()`, which removes it.
- Changing Night mode or a band with a gain set keeps the gain.

**Verification:** the audio-equalizer CTest passes with the new scenarios and the existing ones.

### U2. Loudness measurement and storage

**Goal:** a self-contained model that measures a file's audio streams with FFmpeg, turns levels into gains and stores them per file and stream.

**Requirements:** R3, R9, R10, R12; KTD2, KTD3, KTD6.

**Dependencies:** none.

**Files:**
- `src/desktop/Loudness.h` (new)
- `src/desktop/Loudness.cpp` (new): the FFmpeg arguments, the summary parser, the gain rule and the store. U3 adds the controller to the same files.
- `src/desktop/PlaybackStore.h`, `src/desktop/PlaybackStore.cpp`: expose the current identity digest.
- `src/desktop/LoudnessTests.cpp` (new), registered as the `loudness` CTest in `src/desktop/CMakeLists.txt`, and `Loudness.cpp` added to the `player-qt` sources. The test runs real FFmpeg on generated files, so it catches a missing filter or a changed log format on each CI platform. It doesn't touch mpv or Playback.

**Approach:**
1. Build the FFmpeg arguments from a stream list (KTD3), and parse the summaries from stderr into a level per stream index.
2. Turn a level into a gain with KTD2's reference, caps, gate and rounding.
3. Store and look up entries as KTD6 describes, under the settings group `loudness`, with a method version constant.
4. Run `ffprobe` for the stream list with the same arguments as `EpisodeAudio`'s `probe`.

**Patterns to follow:** `Analysis::run` and `Analysis::probe` in `EpisodeAudio.cpp` (process handling, `-protocol_whitelist`); `identities()` and `digest()` in `PlaybackStore.cpp`; the `CHECK` macro and `QTemporaryDir` fixtures in `EpisodeAudioTests.cpp`.

**Test scenarios:**
- A video with a quiet stereo tone and a loud one in two streams yields two levels about 22 dB apart, each within 0.5 LU of `ffmpeg -af ebur128` run alone.
- A stream of digital silence yields "no level", and its gain is 0 dB.
- Gain rule: −30 LUFS gives +7.0 dB, −14 gives −9.0, −45 gives +10.0 (capped), −50 gives +10.0, −1 gives −20.0 (capped), and −70 or lower gives no correction.
- Parser: output with no `Summary`, a truncated run or garbage yields no levels rather than a wrong one.
- Store: a level saved for stream 2 is found for stream 2 and not for stream 1.
- Store: after the file is rewritten with a new size or modification time, the entry is stale.
- Store: an entry with an older method version is stale.
- Store: renaming the file on the same volume keeps its entry.
- A file with no audio stream yields no streams to measure and stores nothing.

**Verification:** the new CTest passes in the container. CI runs it on macOS and both Windows builds.

### U3. Loudness controller in Playback

**Goal:** with the switch on, videos are measured and play at their corrected level as R5–R12 describe.

**Requirements:** R2, R5, R6, R7, R8, R9, R10, R11, R12; KTD4, KTD5, KTD7, KTD8.

**Dependencies:** U1, U2.

**Files:**
- `src/desktop/Loudness.h`, `src/desktop/Loudness.cpp`: the controller.
- `src/desktop/Playback.h`, `src/desktop/Playback.cpp`
- `src/desktop/smoke.sh`: a `Loudness` fixture folder.
- `src/desktop/LoudnessChecks.inc` (new), included from `src/desktop/Smoke.cpp`. Smoke drives the real app headless with mpv's null output, so it proves timing, ordering and the chain but not what the speakers play; U1's CTest covers that.

**Approach:**
1. Give `Playback` a `Loudness` member and a method that applies a gain to the active deck's equalizer, then re-places the sleep fade when that installed the chain (KTD8).
2. In `fileLoaded`, before `active->equalizer->begin`, look up the selected stream's stored gain for a video with the switch on, and use 0 dB otherwise (R2, R5).
3. Wire the controller to `mediaChanging` (gain to 0, cancel what's no longer wanted), `mediaReady`, `folderChanged` and `policyChanged` (wanted list from KTD5), and audio track changes in `selectTrack` (R9).
4. Add the `MPV_EVENT_PLAYBACK_RESTART` commit for the active deck (KTD7).
5. Give the controller read-only properties for smoke: the target gain, the applied gain, whether a measurement is running, and how many runs it has started.
6. In `smoke.sh`, add a `Loudness` folder: `Episode 1.mkv` with a quiet tone, `Episode 2.mkv` with a loud one, `Episode 3.mkv` with one quiet and one loud stream, `Episode 4.mkv` with digital silence, and `Theme.m4a` with audio only. Use 12-second 64×36 video like `Sync/Long.mkv`. Reuse `Sync/Silent.mkv` for a video without audio.

**Execution note:** start with the AE1 smoke check failing, since it exercises measuring ahead, storing and applying at load together.

**Patterns to follow:** `Segments` (connections to `mediaChanging`, `mediaReady`, `folderChanged` and `tracksChanged`); `Playback::setEqualizer` (apply, then `placeSleepFade`); `CrossfadeChecks.inc` and `SleepTimerChecks.inc` (reading the `af` property, waiting on conditions, Always load next).

**Test scenarios:**
- With the switch off, playing `Episode 1.mkv` starts no measurement and `af` has no `volume@gain`.
- Covers AE2. With the switch on and nothing stored, `Episode 1.mkv` starts at 0 dB. Within a few seconds the target becomes about +7 dB, and the applied gain passes through intermediate values before reaching it about a second later.
- Covers AE1. With Always load next, while `Episode 1.mkv` plays, `Episode 2.mkv` gets a stored measurement. When episode 1 ends, episode 2 starts with the applied gain already equal to its negative target, and `af` contains `volume@gain` from the first position report.
- Covers AE4. Reopening `Episode 1.mkv` starts corrected and the run count doesn't grow.
- Under Ask every time, the file in the "Load the next file?" prompt is the one measured.
- Under Never load next, the file **Next** opens is measured while the current one plays, and pressing **N** opens it already corrected.
- Opening `Episode 2.mkv` while it is being measured as the next file lets that run finish, and its gain then ramps in.
- Opening a file in another folder while `Episode 2.mkv` is measured as the next file cancels that run and stores nothing.
- Covers R9. In `Episode 3.mkv`, switching from the quiet stream to the loud one applies the loud stream's stored gain without a new run.
- Covers AE5. Turning the switch off during `Episode 1.mkv` ramps the applied gain to 0 dB while the position keeps advancing and the file isn't reloaded. Turning it back on ramps to the stored gain.
- Turning the switch off during a run stops the FFmpeg process.
- Covers R12. `Episode 4.mkv` and `Sync/Silent.mkv` play at 0 dB with no error card, and the next open of `Episode 4.mkv` doesn't measure it again.
- Covers AE3. `Theme.m4a` in the mini player starts no measurement and has no `volume@gain`.
- Covers R11. With Night mode on and a gain applied, `af` lists `volume@gain` before `acompressor` and `alimiter`.
- Covers R11. A minute sleep timer whose fade is running when the gain first installs the chain still has `@sleepfade` after `@equalizer`, and still pauses.
- Covers R11. Changing the volume and muting with a gain applied keeps the target and applied gain unchanged.
- A seek during a ramp lands with the gain the ramp had reached, and the ramp still finishes.
- Returning to History during a run stops it.

**Verification:** the new smoke checks pass, and the existing equalizer, crossfade, sleep timer and mini player checks still pass. Smoke prints 700+ PASS lines in total.

### U4. The switch in Settings → Audio

**Goal:** the switch appears in Settings → Audio, saves across launches and drives the controller.

**Requirements:** R1; KTD9.

**Dependencies:** U3.

**Files:**
- `src/desktop/Preferences.h`, `src/desktop/Preferences.cpp`
- `src/desktop/AudioPage.qml`
- `src/desktop/PreferencesChecks.inc`

**Approach:**
1. Add the `evenLoudness` property, read at startup, saved on change, passed to `Playback`, and set to false by `resetPlayback()`.
2. Add a card to `AudioPage.qml` before the Equalizer card, with a `SettingsCheck` (`objectName: "evenLoudness"`) and a secondary line such as "Plays each video at a similar level. Player measures videos in the background; music isn't changed."

**Patterns to follow:** the `rememberVolume` check in `PlaybackPage.qml`; the `crossfade` property flow in `Preferences.cpp`; the crossfade hint in `AudioPage.qml`.

**Test scenarios:**
- Covers R1. The switch is off on a fresh profile, and toggling it sets the controller's state and the `evenLoudness` setting.
- **Restore all playback defaults** turns it off.
- In short windows (the compact layout), the card and its hint stay visible and readable.

**Verification:** scenarios pass in smoke. An Xvfb + XTEST run of the real app shows the card in Settings → Audio, and clicking it ticks the box.

### U5. Desktop guide

**Goal:** the guide explains the switch.

**Requirements:** R13.

**Dependencies:** U4.

**Files:** `src/desktop/README.md`, `docs/guide.md`.

**Approach:** add a short subsection after **Equalizer**. It covers where the switch is, that it applies to videos only and not music, that Player measures the current and next video by reading the whole file in the background (slower on network drives), and that a new video moves to its level about a second after its measurement finishes. It also explains how it differs from Night mode: it evens out the difference between videos, while Night mode narrows loud and quiet within one. `docs/guide.md` gets one line naming the switch and pointing at the README, like the sleep timer and wheel volume lines.

**Test expectation:** none -- documentation only.

**Verification:** the README section and the guide line exist and name the exact Settings path and switch label from U4.

---

## Verification Contract

| Gate | Command or check | Applies to |
|---|---|---|
| Linux build and unit tests | In the `player-qt-ci:26.04` container with the worktree mounted read-only at `/src` and the `player-qt-build-loudness` volume at `/build`, with no `apt`: `cmake -S /src -B /build`, `cmake --build /build`, `ctest --test-dir /build`. Expect `audio-equalizer` and `loudness` to pass. | U1, U2, all |
| Linux smoke | From `/src/src/desktop`: `xvfb-run -a bash smoke.sh /build/src/desktop/player`. Expect the new loudness PASS lines and 700+ in total. | U3, U4 |
| UI check | Real app under Xvfb with `xtest.py`: open Settings → Audio, take an `ffmpeg -f x11grab` screenshot of the card, click the switch, confirm it ticks. | U4 |
| macOS, Windows ARM and Windows x64 | CI on the pull request. | all |
| Manual listening | Owner: switch on, play two episodes from different releases in a row under Always load next; turn the switch on and off mid-episode; play an album in the mini player. | AE1, AE2, AE3, AE5 |

---

## Definition of Done

- Every requirement R1–R12 has a passing CTest or smoke check. R13 is met by the README section and the guide line.
- Linux CTest and smoke pass in the container, and CI passes on the pull request.
- With the switch off, `af` is the same as on `main` for every file in a normal smoke run.
- If #213 merged first, its loop checks pass with the switch on, and the gain survives a loop return.
- No experimental or abandoned code remains in the diff, including debugging output.
- The pull request closes #191.
