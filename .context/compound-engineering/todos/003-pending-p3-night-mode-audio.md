---
status: pending
priority: p3
issue_id: "003"
tags: [player, feature, audio, backlog]
dependencies: []
---

# Night Mode for audio

## Problem Statement

Reduce the volume gap between quiet dialogue and loud scenes so watching requires fewer manual volume adjustments.

## Findings

- Player has volume, mute, track selection, and audio timing controls, but no Night Mode or dynamic-range controls.
- The user requested backlogging this idea on 2026-11-21; implementation is deferred.

## Proposed Solutions

- Add Off / Gentle / Strong presets to the audio menu, with local playback processing and persistence across episodes and launches.
- Consider a single toggle if listening tests show two strengths are unnecessary. Choose processing and tuning during implementation.

## Recommended Action

Deferred; await selection for implementation.

## Acceptance Criteria

- [ ] Reduce loud peaks relative to quieter passages without clipping.
- [ ] Allow changing the mode during playback and restoring original audio with Off.
- [ ] Remember the selected mode across files and launches.
- [ ] Keep media files unchanged and processing local.
- [ ] Verify playback, audio-track changes, and timing with headless checks; evaluate audio quality with representative samples.

## Work Log

### 2026-11-21 — Backlogged

Captured the proposed feature at the user's request. No implementation started.
