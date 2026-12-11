---
title: GTK enum constants go missing on Swift 6.2 unless the file also imports CAdwaita
date: 2026-12-11
category: build-errors
module: PlayerGTK
problem_type: build_error
component: tooling
symptoms:
  - "CI Linux job (swift:6.2-noble) fails with cannot find 'GTK_PHASE_CAPTURE' in scope"
  - The same file builds locally on a newer Swift and in a 6.2 container at full parallelism
root_cause: config_error
resolution_type: code_fix
severity: medium
retire_when: "CI moves off Swift 6.2 (the container line in .github/workflows/ci.yml) and a PlayerGTK file that uses a GTK enum constant without importing CAdwaita still builds there with swift build -j 4"
tags: [swift-6-2, gtk4, libadwaita, clang-modules, modulemap, linux-ci, parallel-build]
---

# GTK enum constants go missing on Swift 6.2 unless the file also imports CAdwaita

## Problem

A PlayerGTK file that imported only `CGtk4` used `GTK_PHASE_CAPTURE`. It compiled on the local toolchain and failed on the CI Linux job, which builds in the `swift:6.2-noble` container. The fix was to add `import CAdwaita` to that file, on the PR #21 branch.

## Symptoms

- CI Linux build error: `cannot find 'GTK_PHASE_CAPTURE' in scope` in `Sources/PlayerGTK/TimelineBookmarks.swift`.
- The local machine runs Swift 6.4, and the build there was clean.
- A fresh `swift:6.2-noble` container with the CI packages installed also built cleanly with a plain `swift build`, which uses all 22 cores on this machine.

## What Didn't Work

- **Reproducing with the toolchain version alone.** Matching the CI image was not enough. The error appeared only after limiting parallelism with `swift build --product Player -j 4`, which approximates the 4-core GitHub runner.
- **Assuming the symbol is missing from GTK 4.14.** `GtkPropagationPhase` is old GTK 4 API, and other files in the same target (`MainWindow.swift`, `ControlsBar.swift`, `ShortcutsDialog.swift`) use `GTK_PHASE_CAPTURE` without trouble. What they have in common is that each one also imports `CAdwaita`.

## Solution

Import both C modules in any PlayerGTK file that uses GTK enum constants:

```swift
import CAdwaita
import CGtk4
```

Before the fix, `TimelineBookmarks.swift` started with `import CGtk4` only.

## Why This Works

GTK's headers reach Swift through two system modules:
- `Sources/CGtk4/shim.h` includes `<gtk/gtk.h>`.
- `Sources/CAdwaita/shim.h` includes `<adwaita.h>`, which includes GTK again.

Both module maps are `[system]` and `export *`. When two modules textually contain the same headers, Clang can assign a declaration to either module. On Swift 6.2 this assignment depends on which files are batched together in a compile job, so it changes with the number of jobs. When GTK's enum constants end up owned by `CAdwaita`, they are invisible to a file that imports only `CGtk4`. Importing both modules makes the constant visible in every batching.

Swift 6.4 did not show the problem in this project, though this session did not establish whether newer compilers fixed it or only batch differently. The `CAdwaita` import is the dependable rule while CI stays on 6.2.

## Prevention

- **Any new PlayerGTK file that calls GTK should import `CAdwaita` as well as `CGtk4`.** This holds even when the file uses no `adw_` API. Most PlayerGTK files already do this.
- **Reproduce Linux CI failures with limited parallelism.** In the `swift:6.2-noble` container, build with `swift build --product Player -j 4` and test with `dbus-run-session -- env PLAYER_PRIVATE_SESSION_BUS=1 swift test -j 4`. A full-parallelism build can pass where CI fails.
- **A source-scan test could enforce the rule but has not been written.** It would require every PlayerGTK file that imports `CGtk4` to also import `CAdwaita`. Writing it would first mean adding the import to the files that currently lack it, such as `Sources/PlayerGTK/VideoArea.swift`, `Sources/PlayerGTK/MPRIS.swift`, `Sources/PlayerGTK/GLibScheduler.swift`, `Sources/PlayerGTK/GTK/Casts.swift` and `Sources/PlayerGTK/GTK/Signals.swift`. Whether each of them is exposed depends on which GTK constants it uses and how it is batched.

## Related Issues

- PR #21 (Linux GNOME integration), where the CI failure occurred and the fix was committed. The PR was still open on 2026-12-11.
