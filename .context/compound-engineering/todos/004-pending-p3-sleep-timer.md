---
status: pending
priority: p3
issue_id: "004"
tags: [player, feature, playback, backlog]
dependencies: []
---

# Sleep timer and stop after this episode

## Problem Statement

Let the user stop playback automatically after a chosen duration or the current episode, without changing their usual next-file preference.

## Findings

- Player already supports next-file completion preferences and saves playback progress.
- There is no sleep timer or temporary stop-after-this-episode control.
- The user requested backlogging this idea on 2026-11-21; implementation is deferred.

## Proposed Solutions

- Offer timed presets and Stop after this episode, with a visible active state and cancellation.
- Decide timer behavior during pauses and file changes when implementing; keep the behavior explicit to the user.

## Recommended Action

Deferred; await selection for implementation.

## Acceptance Criteria

- [ ] Support timed stopping and stopping at the end of the current episode.
- [ ] Save progress when playback stops.
- [ ] Suppress next-file autoplay/prompt for this stop without changing the saved completion preference.
- [ ] Show the active timer and allow cancellation.
- [ ] Define pause, file-change, and app-relaunch behavior and verify it with headless checks.

## Work Log

### 2026-11-21 — Backlogged

Captured the proposed feature at the user's request. No implementation started.
