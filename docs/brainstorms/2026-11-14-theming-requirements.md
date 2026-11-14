---
date: 2026-11-14
topic: theming
---

# Theme and Appearance Experience

## Problem Frame
Appearance currently combines independent skin, mode, and color controls whose effects are difficult to predict. Custom skins behave differently from built-ins, native controls can retain the wrong contrast, and controller height has no visible reference while editing Settings.

## Requirements
- R1. Every theme has a name and separate light and dark palettes, each containing accent and background colors. Appearance offers System, Light, and Dark for every theme. Changing mode keeps the selected theme.
- R2. Theme selection uses visual cards for built-in and saved themes. Selecting a card applies it immediately. Use "theme" consistently in the interface.
- R3. Customization edits a draft with a name and light/dark palette selector beside a representative preview. Save commits both palettes and selects the saved theme; Cancel discards draft changes. Editing a built-in saves a custom copy. Saved themes can be updated, duplicated, and deleted.
- R4. Existing custom skins retain their names and original palette. Generate a usable counterpart for the missing mode. Preserve the active appearance, colors, and controller settings when migrating, including unsaved legacy color overrides.
- R5. Preview text, fields, primary actions, progress, and playback controls. Derive readable foregrounds and control surfaces from the chosen background; keep native controls consistent with the effective appearance. Distinguish a palette being edited from the application's selected appearance.
- R6. Appearance Settings has a coherent order: appearance mode and theme selection, theme customization, then controller layout. All Settings pages share spacing, section hierarchy, description typography, and legible controls. Resize the window appropriately and retain scrolling for small displays or large theme collections.
- R7. Controller layout includes a live sample player rail that changes with the height slider and previous/next toggle. Show the actual height in points. Preview changes without opening a video. Keep the preview bounded so changing height does not make the slider jump.
- R8. Theme editing has Save/Cancel semantics; mode, theme selection, and controller layout apply immediately. Clearly scope restore actions and preserve user-created themes when restoring defaults.
- R9. Validate migration, palette selection, draft isolation, persistence, System appearance changes, and control contrast. Run automated tests headless and capture offscreen appearance previews for inspection.

## Success Criteria
- A user can select any theme and switch Light/Dark/System without mismatched input contrast or losing the theme.
- A user can create one theme with two palettes, cancel an edit without changing the app, and recover the saved palettes after restart.
- Existing custom themes and current customized colors survive the upgrade.
- Moving the controller slider visibly changes a representative rail at the displayed height, with no media or foreground test windows required.
- Theme selection and controller layout remain understandable alongside Playback, Subtitles, and Integrations.

## Key Decisions
- Two palettes per theme: explicitly selected by the user.
- Include Settings coherence and a controller preview: explicitly requested by the user.
- Generate only the missing counterpart during migration; keep the original palette intact.
- Keep theme editing focused on name, accent, and background. Other visual roles are derived.

## Scope Boundaries
- No theme sharing service, import/export format, wallpaper, or per-video themes.
- Preserve existing playback, subtitle, and integration functionality.

## Next Steps
Implement the accepted direction, verify headlessly, and install the updated local app.
