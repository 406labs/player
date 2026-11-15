---
status: pending
priority: p3
issue_id: "001"
tags: [subtitles, timing, ux]
dependencies: []
---

# Visual subtitle drift gestures

## Problem Statement

Constant shifts fix offsets and sudden timing jumps, but cannot correct subtitles that drift progressively over time.

## Findings

The user deferred visual drift gestures on 2026-11-15. Implement only drag (all lines) and Command-drag (current and later lines) for now. Existing two-point drift controls remain available in the original subtitle sync panel.

## Proposed Solutions

Add Shift-drag for whole-track drift correction and Command-Shift-drag for current-and-later drift correction. Establish an earlier reference line that stays aligned while dragging a later line sets the second reference. Decide how the anchor is chosen and how corrections behave before/after each anchor before implementation. An explicit anchor button is clearer than an implicit anchor, but adds a setup step.

## Recommended Action

Deferred at the user's request; revisit anchor behavior and previews before implementation.

## Acceptance Criteria

- [ ] Define anchor selection and behavior when no valid anchor exists.
- [ ] Shift-drag corrects drift across the whole track.
- [ ] Command-Shift-drag corrects current and later lines while preserving earlier lines.
- [ ] Preview affected lines, support cancellation and undo, and persist/export the correction.
- [ ] Verify playback and all gesture combinations headlessly.

## Work Log

### 2026-11-15

Recorded the user's proposed modifier mapping and explicit decision to defer drift gestures.
