---
title: Audio Equalizer - Plan
type: feat
date: 2026-12-16
topic: audio-equalizer
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Audio Equalizer - Plan

> **Scope update** — The first release offers Flat, Bass boost and Vocal clarity in Audio settings and the playback context menu. [Feature #106](https://github.com/406labs/player/issues/106) tracks the Custom controls described below, including draggable bands and saved levels.

## Goal Capsule

- **Objective:** Someone listening to music in Player can make it suit their headphones, speakers or recording, and hear the change as they make it.
- **Means:** FFmpeg equalizer and limiter filters inside mpv, changed while the track plays (KTD1, KTD2).
- **Product authority:** issue #92 (`406labs/player`) and the decisions below.
- **Execution profile:** one pull request from `feat/audio-equalizer` to `main`, closing #92. It doesn't depend on #102 (audio sync). Both edit `Playback` and `CMakeLists.txt`, so whichever merges second may need a small merge. Recheck open pull requests for #92 before implementing and before opening it.
- **Stop conditions:** stop and ask if the macOS packages lack a filter, or if a change during playback can't be made without an audible gap.
- **Finishes and ships:** the implementing agent tests on Linux and Windows x64, opens the pull request and watches CI. It never merges. The owner judges the presets by ear.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: unchanged. The deferred questions are resolved in the Planning Contract.

### Summary

**Settings → Playback → Audio** gains an equalizer with **Flat**, **Bass boost**, **Vocal clarity** and **Custom**. Custom has five bands. Changes apply to the playing track at once, and Player remembers them.

### Problem Frame

Volume is the only way to change how music sounds in Player. A listener with thin headphones, a boomy speaker or a recording with buried vocals has to use another app or a system-wide equalizer, which also changes everything else they hear.

### Key Decisions

- **Five bands in Custom.** Enough to fix a specific problem and clear without audio knowledge. Governs R3. (session-settled: user-directed — chosen over ten bands, which take more room and skill, and three, which can't target vocals)
- **Audio files only.** Videos sound as they do today. Governs R2. (session-settled: user-approved — the issue asks for audio files)
- **Presets are fixed.** The band controls appear only in Custom, which keeps its own levels. Governs R3, R5. (session-settled: user-approved — stated in the confirmed scope)
- **Contain peaks instead of lowering the track.** A boost must not distort, and turning the whole track down would make presets sound weaker. Very high settings can sound slightly compressed. Governs R7. (session-settled: user-approved — chosen over lowering the volume to make room)
- **One setting for all music.** Governs R8. (session-settled: user-approved — chosen over a setting per track or folder)

### Requirements

**Choosing a sound**

- R1. The Audio page offers Flat, Bass boost, Vocal clarity and Custom. Flat is the default.
- R2. The equalizer applies to audio-only files and never to videos.
- R3. Choosing Custom shows five controls: bass, low mids, mids, presence and treble. Each goes from -12 to +12 dB in 1 dB steps and shows its value. A button sets all five to 0.
- R4. The controls work with the keyboard and screen readers, and the page stays usable in the smallest Settings window.

**Sound**

- R5. Choosing a preset or moving a band changes the playing track without restarting it, seeking or leaving a gap. While paused, the change is heard when playback resumes.
- R6. Flat, and Custom with every band at 0, sound exactly as Player does without an equalizer, at the same volume.
- R7. A boost doesn't make loud passages distort.

**Remembering**

- R8. Player keeps the chosen option and the Custom levels between launches and applies them to every audio file. Switching to a preset and back to Custom restores the levels.
- R9. Restoring the playback defaults returns the equalizer to Flat and the Custom levels to 0.

### Acceptance Examples

- AE1. Custom keeps its levels
  - **Covers R8.**
  - **Given:** Custom has bass at +6 dB and treble at -3 dB.
  - **When:** the listener chooses Bass boost, then Custom, then closes and reopens Player.
  - **Then:** Custom still has bass at +6 dB and treble at -3 dB, and it is still selected.
- AE2. Changing during playback
  - **Covers R5.**
  - **Given:** a track is playing at 1:00.
  - **When:** the listener raises bass from 0 to +6 dB.
  - **Then:** the bass gets louder while the track continues from 1:00 with no silence or jump.
- AE3. Music, then a video
  - **Covers R2.**
  - **Given:** Bass boost is selected and a track is playing.
  - **When:** the listener opens a video, then another track.
  - **Then:** the video plays unchanged, and the next track has Bass boost.
- AE4. Loud music with a strong boost
  - **Covers R7.**
  - **Given:** a track that already reaches full level, at 100% volume.
  - **When:** the listener sets bass to +12 dB.
  - **Then:** the output stays within full level without clipping.

### Success Criteria

- Measured on recorded output, each band changes its own range by about the chosen amount and leaves distant ranges nearly unchanged.
- Vocal clarity makes speech and vocals stand out, and Bass boost is clearly audible, without either one sounding like a volume change.

### Scope Boundaries

- Saving several custom sounds with names.
- More presets.
- A shortcut or menu outside Settings.
- Equalizing videos.
- Making the visualizer react to the equalizer. It analyzes the original file.
- Matching loudness between tracks.

### Dependencies / Assumptions

- Player plays through libmpv, which can filter audio with FFmpeg. The Linux test image and the MSYS2 packages have the equalizer and limiter filters. The macOS packages are checked in CI.
- The band frequencies, widths and preset levels (KTD3, KTD4) come from measured curves. The owner judges them by ear.

### Sources / Research

- `src/desktop/AudioPage.qml`: the page that gains the equalizer, with its compact layout for short windows.
- `src/desktop/Preferences.h`, `src/desktop/Preferences.cpp`: how audio choices such as `audioIntensity` are saved and restored.
- `src/desktop/Playback.cpp`: the player setup, volume and `hasVideo`, which separates audio-only files from videos.
- `src/desktop/AudioVisualizer.cpp`: the visualizer reads the file itself, not the player's output.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **One labelled filter chain in mpv:** five FFmpeg `equalizer` bands followed by `alimiter`, in double precision. `alimiter` runs with its automatic level off, a limit of 1 and latency compensation. At 0 dB this chain returned 16-bit audio bit for bit; in single precision it changed some samples by one step. Covers R6, R7.
- KTD2. **Change levels with `af-command`, not by replacing the chain.** In a test, +6 dB on one band took effect during playback with no lost samples. Removing the chain dropped the 5 ms held by the limiter, which is heard as a click. Send the command synchronously and check its result: mpv rejects it until the chain has received audio, as when playback is paused right after adding it. In that case write the whole chain again with the current levels, without reporting an error. Covers R5.
- KTD3. **Bands at 60 Hz, 250 Hz, 1 kHz, 3.5 kHz and 10 kHz, each two octaves wide.** Measured, a band set to +6 dB gives +6 dB at its center, about +3 to +4 dB an octave away and under 1.5 dB at the next band. Covers R3.
- KTD4. **Preset levels,** in band order: Bass boost is +6, +3, 0, 0, 0. Vocal clarity is -2, -2, +2, +4, +1. Flat is all zeros.
- KTD5. **Add the chain only when it is needed.** A track that starts in Flat has no chain. Choosing another sound adds it; in a test, adding it during playback lost no samples. Returning to Flat sets the bands to 0 and keeps the chain until the next file, because of KTD2. Videos never get one. Use `af add` and `af remove` with the label, so other filters stay. Covers R2, R6.
- KTD6. **Write the current levels into the chain before every seek and audio track change.** mpv rebuilds the chain on a seek and forgets levels set with `af-command`: in a test, a band at -12 dB returned to 0 after one. Writing it just before the seek is inaudible, since the seek already interrupts the sound. Reapplying afterwards let about half a second play with the old levels. Covers R5, R8.
- KTD9. **Use the room that the volume leaves.** mpv applies the volume after the filters. With a limit at full level, a boost on a loud master turned the whole track down by about 3 dB. The limit now rises as the volume falls, up to 8 times full level, and changes with `af-command`. This needs floating-point output, because 16-bit output clips before the volume is applied. At 100% volume there is no room, and the limiter still turns loud music down. Covers R7.
- KTD7. **Start each file clean.** mpv keeps `af` between files and fills its output while a new file is still paused, so a video could start equalized and a track could start without its equalizer. Clear `af` in the `loadfile` options and the installed state in `resetMedia`. Add the chain after `restoreTracks()`, when `hasVideo` is known, and before the start seek. If there is no start seek, seek exactly to 0 so the buffered audio is replaced. Covers R2, R8.
- KTD8. **Write the levels again after mpv rebuilds its audio output.** Changing or unplugging an audio device resets the chain to the levels last written. On `MPV_EVENT_AUDIO_RECONFIG`, write the chain only if those differ from the current ones, so it can't loop. Covers R8.

### High-Level Technical Design

```mermaid
stateDiagram-v2
  [*] --> NoChain: audio file opens in Flat
  [*] --> Active: audio file opens with another sound
  [*] --> Video: video opens
  NoChain --> Active: preset or band changes, add the chain
  Active --> Active: level changes, af-command
  Active --> Active: seek or track change, write levels first
  Active --> Active: audio device changes, write levels again
  Active --> Zeroed: Flat, all bands to 0
  Zeroed --> Active: preset or band changes
  NoChain --> [*]: next file
  Active --> [*]: next file
  Zeroed --> [*]: next file
  Video --> [*]: next file
```

### Assumptions

- mpv 0.37 or later accepts a target filter in `af-command`. The versions in use are newer.
- A change made while paused can take up to about 0.5 s to be heard after resuming, because mpv has already buffered that audio.
- The macOS packages include FFmpeg's built-in audio filters, as a default build does.

---

## Implementation Units

### U1. Equalizer sound

- **Goal:** Player can apply five band levels to the playing audio file and change them live.
- **Requirements:** R2, R5, R6, R7; AE2, AE3, AE4; KTD1, KTD2, KTD3, KTD5, KTD6, KTD7, KTD8.
- **Dependencies:** none.
- **Files:** `src/desktop/AudioEqualizer.h`, `src/desktop/AudioEqualizer.cpp`, `src/desktop/AudioEqualizerTests.cpp` (new); `src/desktop/Playback.h`, `src/desktop/Playback.cpp`, `src/desktop/CMakeLists.txt`, `src/desktop/AudioChecks.inc`.
- **Approach:** `AudioEqualizer` works on an mpv handle and knows the chain, the current levels and whether the chain is installed. `Playback` tells it when a file is ready and whether it has video, and calls it before a seek that is really sent (`seekTo`) and an audio track change (`selectTrack`). Follow KTD7 in `load`, `resetMedia` and `fileLoaded`, and KTD8 where `Playback` handles mpv events.
- **Execution note:** write the tests against recorded output first. They play generated tones through a real mpv with `ao=pcm` and an `arealtime` filter, so changes land at a known point. Wait for mpv's reported position, not for a fixed time, so slow CI machines don't matter. `playback-errors-tests` already links libmpv on every platform. That suite can't see mistakes in `Playback`, so the smoke checks below cover the calls.
- **Test scenarios:**
  - With tones at 60 Hz and 3.5 kHz playing, setting bass to +6 dB raises the first by 6 dB within 0.5 dB and leaves the second within 0.5 dB. The output has as many samples as the input and no jump larger than the tones can make.
  - With a track playing in Flat, choosing Bass boost adds the chain with no lost samples and the new levels.
  - Covers AE4. Recorded as 32-bit float, a tone at 98% level with bass at +12 dB never goes past full level and stays within 1 dB of it. A 16-bit recording can't show this, because the conversion clips on its own.
  - Starting in Flat returns the input bit for bit. So does choosing Bass boost and then Flat, once the bands are at 0.
  - After setting bass to -12 dB and seeking to a passage with a different tone, that tone is already at its new level when it starts.
  - Paused in Flat, moving a band several times and resuming gives the last level within 0.5 s, with no error.
  - After mpv's audio output is reloaded (`ao-reload`), the current levels still apply.
  - Smoke: in the app, change a level, seek, and `af` holds the new level. Open a video and `af` is empty from the start. Open a track after it and `af` has the chain with the same levels.
- **Verification:** the new suite passes on Linux and in the Windows VM.

### U2. Settings and saved levels

- **Goal:** the listener can choose a sound and adjust Custom, and Player remembers it.
- **Requirements:** R1, R3, R4, R8, R9; AE1; KTD4.
- **Dependencies:** U1.
- **Files:** `src/desktop/Preferences.h`, `src/desktop/Preferences.cpp`, `src/desktop/AudioPage.qml`, `src/desktop/SettingsSlider.qml`, `src/desktop/PreferencesChecks.inc`, `src/desktop/AudioChecks.inc`.
- **Approach:** save the choice and the five Custom levels, one whole-number property each so `SettingsSlider` can bind them, next to `audioIntensity`, with unknown choices read as Flat and levels limited to whole numbers from -12 to 12. Add an **Equalizer** card below the visualizer card. It has `SettingsSegments` for the four sounds and, in Custom, five `SettingsSlider` rows and **Reset bands**. Add a signed option to `SettingsSlider`: "+6 dB", "−3 dB" and "0 dB", also given to screen readers. `resetPlayback()` also resets the equalizer. When the heading and the four segments don't fit in the card's width, put the segments below it. The card uses the page's compact spacing. A secondary line says "Applies to audio files. Videos keep their original sound." It stays visible in short windows, because a listener with a video open would otherwise hear no change.
- **Keyboard:** the card starts below the visible part of the page, and the Settings `ScrollView` doesn't follow focus. Scroll the focused control into view, as `WhatsNew.qml` does. The checks also scroll before they click.
- **Labels:** "Equalizer" for the segments, and Bass, Low mids, Mids, Presence and Treble. **Reset bands** is always enabled in Custom
- **Test scenarios:**
  - The card says that the equalizer applies to audio files. The page opens in Flat with no sliders. Choosing Custom shows five at 0 dB.
  - Covers AE1. Set bass to +6 and treble to -3, choose Bass boost, then Custom: the sliders show +6 and -3. A new `Preferences` object reads the same choice and levels.
  - Choosing a preset while a track plays keeps its position and paused state. With a video open, it leaves `af` empty.
  - At 660×360, Tab reaches every control down to **Reset bands**, and each one is visible when focused.
  - Arrow keys move a focused slider by 1 dB, and each slider has an accessible name.
  - **Reset bands** sets all five to 0 and stays in Custom. **Restore all playback defaults** returns to Flat with the levels at 0.
  - Saved values that are out of range, not numbers or unknown choices load as valid ones.
  - Captures at the normal and the smallest Settings size, in light and dark, show every control inside the window or reachable by scrolling.
- **Verification:** the settings checks pass and the existing visualizer checks keep passing.

### U3. Documentation and a version to listen to

- **Goal:** users know the equalizer exists, and the owner can judge the presets before merging.
- **Requirements:** R1, R2, R3.
- **Dependencies:** U2.
- **Files:** `src/desktop/README.md`.
- **Approach:** add a paragraph under "Audio-only playback". Update the portable copy the owner used for audio sync in `~/.cache/player-audio-sync`, outside the repository, so they can try it with their own music.
- **Test expectation:** none, documentation only. Check each instruction against the built app.

---

## Verification Contract

| Check | How | Covers |
|---|---|---|
| Linux build, CTest and `smoke.sh` under Xvfb | `player-qt-ci:26.04` with the `player-qt-build` volume, repository mounted read-only, no package installs | U1, U2 |
| New checks can fail | remove the limiter, the rewrite before a seek, the fallback while paused and the video exclusion one at a time and see the matching test fail | U1 |
| Windows x64 | `~/.local/share/player-windows/ci.sh` on the implementing machine | U1, U2 |
| macOS and Windows ARM | the `Player desktop` workflow on the pull request, including the new suite | U1, U2 |
| How the presets sound | the owner, with their own music and headphones or speakers | KTD4 |

## Definition of Done

- R1–R9 work and AE1–AE4 have passing tests.
- Flat is bit-identical to Player without an equalizer.
- Linux and Windows x64 pass locally, and all CI jobs pass on the pull request.
- The README describes the equalizer.
- No abandoned code or test-only hooks remain in the diff.
- The pull request closes #92 and says that the presets were chosen from measurements. It isn't merged by the agent.
