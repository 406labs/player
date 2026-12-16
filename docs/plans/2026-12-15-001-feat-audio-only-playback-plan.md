---
title: Audio-only playback in Player
type: feat
status: implemented
date: 2026-12-15
origin: https://github.com/406labs/player/issues/28
---

# Audio-only playback in Player

[Issue #28](https://github.com/406labs/player/issues/28) asks for a recognizable playing and paused state in the space that stays black for audio files. The selected approach combines artwork with a visualization driven by the selected audio track.

## Settings

Use the same sidebar structure as **Integrations**. Under **Playback**, list **General**, **Video**, **Audio** and **Subtitles**. Give Video and Audio separate default player controls. Keep rendering, preview and intro settings on Video. Show volume memory, end-of-file behavior, remembered track choices and the playback reset only on General. Preserve existing preferences.

On Audio, show four selectable previews in a 2×2 grid. Place Horizon and Mixtape above Orbit and Jellyfish. Keep both rows visible at the minimum Settings window size. Apply the selection immediately, even when paused, and remember it for future launches. Restoring playback defaults selects Horizon.

| Choice | What the listener sees |
| --- | --- |
| Horizon (default) | A sunset over water. The sun pulses with bass, the ridges follow frequency bands and the reflections respond to the music. |
| Mixtape | A cassette labeled with the track title. The reels turn, tape moves between them as playback progresses and two meters respond to the music. |
| Orbit | A spinning record surrounded by radial spectrum bars. Omit planets and other orbiting objects. |
| Jellyfish | A luminous jellyfish drifts underwater. Bass pulses its bell, midrange sounds move the tentacles and high frequencies light up the speckles. |

## Playback

- Show the scene inside the existing viewport only when the file has audio and no real video. Treat an embedded cover as artwork. Leave video rendering and transport controls in place.
- Show the title, artist and cover when available. Fall back to the filename without its extension and an accent-colored record. Omit a missing artist. Elide long titles and keep the playback state readable at small sizes.
- Show a play or pause symbol and a matching text label. Freeze motion while paused. Stop analysis when the scene is hidden or the media changes. Keep the current track audible when switching styles.
- Use the existing local FFmpeg helper to read up to 30 seconds of mono samples at a time. Align analysis with playback position and audio delay. Muting the output leaves the visualization active. If decoding fails, keep the scene, track details and controls available.

## Verification

Run the desktop CTest suite and headless smoke tests with both rendering paths. Cover settings navigation, preview selection and persistence, untagged audio, embedded art, tone and silence, pause and seek, switching back to video and unavailable video-only actions. Review the compact and regular Settings windows and each scene.
