---
title: Linux Port with Shared Layers - Plan
type: feat
date: 2026-12-07
topic: linux-port
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Linux Port with Shared Layers - Plan

## Goal Capsule

- **Objective:** A Linux desktop user can install Player from a release download and watch local video with resume and history. Adding another platform after Linux only takes a new view layer.
- **Means:** Split the Swift app into a shared domain, application/presentation, and playback-engine layer, with one view module per platform. Move the macOS app onto the shared layers. Build a minimal GTK4 + libadwaita app for Linux (KTD1–KTD5).
- **Product authority:** This Product Contract. Windows and the Linux features beyond the minimal player are not active scope.
- **Execution profile:** One pull request from branch `multiplatform-linux` into `main`. No project rule requires a split. Units land as ordered commits so macOS CI stays green after each one.
- **Stop conditions:** Stop and ask if a macOS feature or smoke check would have to be removed or weakened to proceed (R7). Also stop if the GitHub macOS runner cannot run the smoke tests (U7).
- **Who finishes:** `ce-work` implements on the owner's Linux machine. macOS builds and tests run only in GitHub Actions (see Verification Contract).
- **Open blockers:** None.

---

## Product Contract

Product Contract preservation: unchanged in scope. The resolved Deferred-to-Planning questions were removed from Outstanding Questions and answered in the Planning Contract.

### Summary

Player becomes a layered Swift codebase: a shared core and presentation layer, an mpv engine that each platform gives a render surface, and one view module per platform. macOS keeps every current feature on the new layers. Linux gets a minimal GNOME-native player, built in CI and published as an AppImage next to the macOS release.

### Problem Frame

Player is macOS-only, and its owner also uses Linux (Ubuntu 26.04, GNOME on Wayland), where it cannot run. The obstacle is structural, not just the UI toolkit. `PlayerModel` (1,378 lines) holds most of the app's behavior but is an `ObservableObject` built on AppKit and Combine, neither of which exists on Linux. `MPVEngine` mixes the mpv client with an `NSOpenGLView`. `PlayerCore` imports `CryptoKit` and `Darwin` in a few places and resolves paths and helper tools the macOS way. As things stand, a second platform would mean rewriting the behavior that every platform should share.

### Key Decisions

- **Swift with layered modules and a view module per platform.** Presentation logic is written once, and each platform supplies only views and system integrations. Governs R1–R4. (session-settled: user-directed — chosen over a rewrite in a cross-platform stack such as Qt/QML, Rust, Flutter or Tauri: keep Swift and reuse the existing core.)
- **macOS moves onto the shared layers in this work.** Testing the architecture on two platforms keeps Linux from starting out as a thin fork with duplicated logic. Governs R2, R7. (session-settled: user-approved — chosen over leaving macOS untouched or migrating only the slice Linux uses: logic would be duplicated until a later migration.)
- **Linux v1 is a minimal player.** It ships the playback loop first. Differentiating features follow once the layers have proven themselves. Governs R8–R13. (session-settled: user-directed — chosen over minimal plus differentiating features, and over full parity.)
- **GTK4 + libadwaita for the Linux views.** This matches the owner's GNOME/Wayland desktop, and mpv can render into a GL area under Wayland. Governs R6. (session-settled: user-approved — chosen over Qt 6/QML via C++ interop and over a custom-drawn SDL/GL interface.)
- **Shared observable state uses Swift's Observation framework, not Combine.** Observation ships with the Swift toolchain on Linux, and SwiftUI supports it on macOS 14, the current minimum. Governs R3.
- **AppImage is the Linux release package.** It is one download for most distros and runs without a sandbox, so writing extended attributes on media files keeps working. Governs R16. (session-settled: user-approved — chosen over Flatpak, whose sandbox complicates media-file metadata and helper tools, and over a Ubuntu-only .deb.)
- **Playback progress stays per platform in v1.** Each OS keeps its own store in the existing record format, so sharing across systems can come later without a data migration. Governs R11. (session-settled: user-approved — chosen over a shared attribute name, which would require renaming the macOS attribute and migrating existing records.)

### Requirements

**Architecture**

- R1. `PlayerCore` builds and its tests pass on Linux, with no Apple-only imports in the shared domain.
- R2. Playback and presentation behavior that does not depend on a platform (playback state, tracks, progress saving, history, folder navigation and the rest of what `PlayerModel` owns today) lives in shared modules that neither import AppKit or SwiftUI nor require Combine.
- R3. Shared presentation state is observable from both SwiftUI on macOS and the GTK views on Linux.
- R4. The mpv playback engine is shared. Each platform supplies only the render surface and its GL context integration.
- R5. OS services sit behind platform-neutral interfaces with one implementation per platform: display-sleep prevention, credential storage, media-key/now-playing integration, revealing a file in the file manager, and Finder-specific tracking. A platform may provide a no-op implementation where v1 does not support the service.

**macOS parity**

- R6. Each platform has its own view module: the existing SwiftUI/AppKit views on macOS and GTK4 + libadwaita views on Linux.
- R7. macOS keeps every current feature and behavior after the migration. The existing unit tests, smoke tests and pane-layout checks still pass.

**Linux v1 player**

- R8. On Linux the user can open a media file from a file chooser, by drag and drop onto the window, or by passing its path on the command line.
- R9. Video plays through mpv in the window under Wayland and X11, with play/pause, seek on a timeline with elapsed time and duration, volume and mute, and fullscreen.
- R10. The user can pick the audio track and the subtitle track (including off) from the tracks mpv exposes.
- R11. Playback position is saved per file and restored when the file is reopened. Records live in a `user.`-namespaced extended attribute and under the XDG data directory, in the same record format as macOS.
- R12. The home screen lists recently played files grouped by folder, with progress, and lets the user resume them. Video still thumbnails on history cards are not required.
- R13. The display does not go idle while video is playing, and the inhibition is released when playback pauses or stops.

**Build and distribution**

- R14. A documented script builds and runs Player on Linux from source against system libmpv and GTK4/libadwaita.
- R15. CI has a Linux job that builds the Linux app and runs the shared-module and `PlayerCore` tests. The existing macOS jobs keep passing.
- R16. Pushing a `v*` tag publishes an x86_64 AppImage for Linux next to the macOS `.dmg` in the same GitHub release. The AppImage bundles libmpv and starts on a system without mpv installed.

### Acceptance Examples

- AE1. **Covers R11.** Given a file played on Linux to 12:30 and closed, when it is reopened, playback resumes at 12:30. Given the same file on an external drive with existing macOS progress, Linux ignores that progress and keeps its own.
- AE2. **Covers R13.** Given video playing on GNOME with a 1-minute idle timeout, the screen stays on. After the user pauses, the normal idle timeout applies again.
- AE3. **Covers R16.** Given a fresh Ubuntu install without mpv or ffmpeg, the downloaded AppImage launches and plays an MKV file.
- AE4. **Covers R7.** Given the branch after migration, `scripts/test.sh` and the macOS smoke tests pass on the macOS CI runner with no feature removed from the README.

### Scope Boundaries

**Deferred for later (Linux)**
- Episode sidebar, skip intro/outro and audio fingerprinting, subtitle timing and the visual subtitle sync waveform, clip export, Picture in Picture, themes and controller layout settings, TVmaze, OpenSubtitles, bookmarks, history card thumbnails, and media keys/now-playing (MPRIS).
- Bundling ffmpeg, ffprobe and fpcalc in the AppImage, until a Linux feature needs them.
- An aarch64 AppImage, Flatpak and distro packages.
- GUI smoke tests on Linux.
- Sharing playback progress between macOS and Linux for the same file.

**Not in this work**
- Windows support. The layering should make it a view-module job later, but no Windows code, build or CI is part of this plan.
- Finder tags and Finder comments on Linux. They are Finder-specific and have no Linux counterpart in v1.

**Considered and not built**
- A fallback progress store for filesystems without `user.*` xattr support (FAT, exFAT, some NFS). `RecordStore` already writes the record under the data directory as well, so a failed attribute write loses nothing. Revisit if resume fails on removable drives.
- Building mpv 0.42 for the AppImage. Distro libmpv 0.37 on Ubuntu 24.04 accepts the init options in `MPVEngine.swift:33-37`. The subtitle-appearance properties need mpv 0.38 and are skipped on Linux v1 (U5). Revisit when a Linux feature needs a newer mpv.

### Dependencies / Assumptions

- A Swift 6.2 toolchain for Linux plus libmpv, GTK4, libadwaita and libepoxy development headers are needed. None of these is installed on the owner's machine yet.
- Assumed: GitHub's macOS runners provide a WindowServer session with OpenGL, so the hidden-window smoke tests can run there (README notes they need one).
- Assumed: swift-corelibs `UserDefaults` persists on Linux under the user's home directory. U4 tests round-trip it.

### Outstanding Questions

**Deferred to Planning**
- None remain. Implementation-time unknowns are listed under Planning Contract › Deferred to Implementation.

**From document review (open)**
- The Objective says another platform "only takes a new view layer", but R4 and R5 also require a render surface and service implementations per platform. A proposed rewording is: "takes a new view module, a render surface and a set of service implementations, with no change to the shared layers." It needs owner approval because the Objective is product-authored.

### Sources / Research

- `Sources/Player/PlayerModel.swift` — `ObservableObject` with AppKit, Combine and UniformTypeIdentifiers imports. This is the presentation logic to extract.
- `Sources/Player/MPVEngine.swift:264` — `VideoView: NSOpenGLView`. `Sources/MPVBridge/MPVBridge.c` includes `<OpenGL/gl3.h>` and resolves GL symbols with `dlsym`.
- `Sources/PlayerCore/RecordStore.swift`, `FinderTags.swift`, `IntroAnalysis.swift`, `IntroFingerprintLibrary.swift`, `IntroStore.swift`, `TVmazeHTTP.swift` — the `CryptoKit`/`Darwin`/`getxattr` uses.
- `Sources/PlayerCore/ExternalTool.swift:7-9` — tool lookup is limited to the app bundle and Homebrew paths.
- `Sources/Player/PlaybackPowerController.swift`, `MediaRemoteController.swift`, `AppCredentialStore.swift`, `FinderTracking.swift` — macOS services to put behind R5's interfaces.
- `Package.swift`, `scripts/build-app.sh`, `scripts/test.sh`, `.github/workflows/ci.yml`, `.github/workflows/release.yml` — macOS-only build, test and release pipeline (`macos-15` runners, Homebrew, `otool`/`install_name_tool`).

---

## Planning Contract

### Key Technical Decisions

- KTD1. **Module layout.** The shared layers are `PlayerCore` (domain, existing, plus the `MainScheduler` protocol so every shared module can use it without a dependency cycle), `PlayerEngine` (mpv client, `PlaybackEngine` protocol, portable `MPVBridge`; depends on `PlayerCore` and `CMpv`), and `PlayerPresentation` (the observable player model, preferences and platform-service protocols). The macOS view module stays the `Player` executable target, so `scripts/build-app.sh` and the smoke-test paths keep working. The Linux view module is a new `PlayerGTK` executable target whose product is also named `Player`. Instantiates R1–R4 and R6.
- KTD2. **`Package.swift` branches on the host with `#if os(Linux)`.** On Linux the manifest declares the GTK system libraries and `PlayerGTK` and omits the AppKit target. On macOS it omits the GTK targets. SwiftPM cannot condition whole targets by platform, and a plain `swift build` would otherwise try to compile the other platform's UI. Shared targets are declared once, outside the branch.
- KTD3. **The whole `PlayerModel` moves to `PlayerPresentation`, gated by platform capabilities.** Its non-AppKit logic, including deferred features (intro/outro, subtitle timing, bookmarks, episodes), becomes shared. A `PlatformCapabilities` value switches off on Linux whatever shells out to helper tools or has no UI there: intro/outro detection, transcript extraction, episode ordering and Finder tracking. This was preferred over splitting the model into a core plus macOS-only feature controllers with hooks. The split would rewrite more working code, which raises the regression risk to R7, and later Linux phases would need the logic in the shared layer anyway. Instantiates R2 and R7.
- KTD4. **All main-thread hops and timers go through a `MainScheduler` protocol.** The macOS implementation uses `RunLoop.main` in `.common` mode and `DispatchQueue.main`. The Linux implementation uses `g_idle_add` and `g_timeout_add`. Shared code never calls `Task { @MainActor }`, `DispatchQueue.main` or `RunLoop.main` directly. A GLib main loop does not drain the libdispatch main queue, so those calls would never run under GTK. Draining that queue from GLib through private libdispatch hooks was rejected as fragile. Because GLib runs on the process main thread, `MainActor.assumeIsolated` inside a scheduler callback stays valid. Instantiates R2 and R4.
- KTD5. **GTK and libadwaita are called through their C APIs.** They come in as SwiftPM `systemLibrary` targets (`CGtk4`, `CAdwaita`, `CEpoxy`) behind a thin Swift shim inside `PlayerGTK`, with no third-party Swift bindings. Adwaita for Swift (AparokshaUI) is archived. makoni/swift-adwaita is young, has one maintainer, needs Swift 6.3 and gtksourceview, and does not wrap GtkGLArea, which is where video renders. The shim needs signal connection through `g_signal_connect_data` with `@convention(c)` thunks plus `Unmanaged` context, and GObject casts. Instantiates R6. (session-settled: user-approved — chosen over Swift GTK bindings: the maintained options are immature and lack GtkGLArea.)
- KTD6. **The shared model is `@Observable` and uses no Combine.**
  - Views observe properties. SwiftUI does this directly. GTK re-arms `withObservationTracking` and hops through the `MainScheduler` before re-reading.
  - OS-service controllers (power, now-playing, title bar, Picture in Picture) subscribe to explicit callback lists on the model, such as playback activity changed, discontinuity and media changed, instead of `$property` publishers.
  - Playback position stays in its own observable object, as `PlaybackProgress` does today, so 0.2 s ticks do not invalidate the whole model.
  - The 50 ms preference debounce becomes a scheduler-based coalescer.
  - `Observations` is not used, because it requires macOS 26.

  Instantiates R3.
- KTD7. **Storage and identity are injected through `PlatformEnvironment`.**
  - The environment carries storage directories, the progress xattr name, capabilities and service implementations.
  - Locations on macOS stay byte-identical to today: Application Support and `com.carlos.player.playback`.
  - Linux uses `$XDG_DATA_HOME/Player` (falling back to `~/.local/share/Player`), `$XDG_CACHE_HOME/Player` and `user.406labs.player.playback`.
  - xattr calls go through one wrapper that picks the 6-argument Darwin or 4/5-argument Glibc signatures.
  - History keeps bookmark data on macOS. On Linux it stores no bookmark and resolves entries by path.
  - Instantiates R11 and R12.
- KTD8. **CryptoKit becomes swift-crypto.** The package depends on swift-crypto (`5.x`), and files import `CryptoKit` when `canImport(CryptoKit)` holds and `Crypto` otherwise. The SHA256 API is identical, so hashes and cache keys do not change on macOS.
- KTD9. **mpv in GtkGLArea follows Celluloid's pattern.** Create the render context in `realize` with the context current. Resolve GL symbols with `eglGetProcAddress` on Wayland and `glXGetProcAddressARB` on X11 (through epoxy), and pass the Wayland or X11 display to mpv. Render into GTK's bound FBO with `FLIP_Y` at device-pixel size. Queue renders from the update callback through `g_idle_add`, and free the context in `unrealize` before the mpv handle. `MPVBridge` gains a caller-supplied proc-address function and per-platform GL headers. Instantiates R4 and R9.
- KTD10. **The AppImage is built in a `swift:6.2-noble` container on Ubuntu 24.04.**
  - It links with `--static-swift-stdlib`.
  - linuxdeploy with the gtk plugin (`DEPLOY_GTK_VERSION=4`) bundles GTK 4.14, libadwaita 1.5 and distro libmpv 0.37 with its dependencies.
  - It runs with `APPIMAGE_EXTRACT_AND_RUN=1`, because containers lack FUSE.
  - GL, EGL, Wayland and X11 libraries come from the host, per the AppImage excludelist.
  - Instantiates R14 and R16. (session-settled: user-approved — chosen over building mpv 0.42 or requiring host GTK: lower CI cost, runs on 24.04+ distros, 22.04 unsupported.)
- KTD11. **Idle inhibition on Linux uses `gtk_application_inhibit` with the IDLE flag.** On Wayland it maps to the idle-inhibit protocol, and on X11 it falls back to the GNOME session manager over D-Bus. The shared rule "loaded, not paused, has a video track" moves out of `PlaybackPowerController` into `PlayerPresentation`, so both platforms apply the same predicate. Instantiates R13.
- KTD12. **One PR for the whole branch** (see Goal Capsule). (session-settled: user-approved — chosen over splitting the macOS migration and the Linux app: no project rule or reviewer requirement calls for a split.)

### High-Level Technical Design

Module dependencies after the change. Arrows point from a module to what it depends on.

```mermaid
flowchart TB
  subgraph Shared
    Core[PlayerCore<br/>domain, stores, subtitles,<br/>MainScheduler protocol]
    Engine[PlayerEngine<br/>MPVClient, PlaybackEngine protocol]
    Bridge[MPVBridge C<br/>render API, injected proc-address]
    Pres[PlayerPresentation<br/>@Observable PlayerModel, PlaybackPreferences,<br/>PlatformEnvironment, service protocols]
  end
  subgraph macOS
    Mac[Player target<br/>SwiftUI/AppKit views, VideoView NSOpenGLView,<br/>IOKit power, MediaPlayer, Keychain, Finder]
  end
  subgraph Linux
    Gtk[PlayerGTK target<br/>GTK shim, AdwApplication, GLArea surface,<br/>GLib scheduler, idle inhibit]
    CG[CGtk4 / CAdwaita / CEpoxy]
  end
  Engine --> Bridge
  Engine --> Core
  Engine --> CMpv[CMpv]
  Bridge --> CMpv
  Bridge -. Linux only .-> CG
  Pres --> Core
  Pres --> Engine
  Mac --> Pres
  Gtk --> Pres
  Gtk --> CG
```

How a model change reaches each platform's UI (KTD4, KTD6).

```mermaid
sequenceDiagram
  participant mpv as libmpv (any thread)
  participant S as MainScheduler
  participant E as MPVClient
  participant M as PlayerModel (@Observable)
  participant V as Views
  mpv->>S: wakeup callback (no mpv calls here)
  S->>E: drain events on main thread
  E->>M: onPlaybackStateChanged / onTracksChanged
  M-->>V: SwiftUI: observed properties re-render
  M-->>S: GTK: withObservationTracking onChange
  S->>V: GTK: re-read and update widgets, re-arm tracking
  M->>M: notify service callbacks (power, now playing)
```

### Assumptions

- A GitHub `macos-15` runner can run `scripts/smoke-test.sh` against a hidden window with OpenGL. If not, U7 stops and the owner runs the smoke tests on a Mac before merge.
- swift-corelibs-foundation on Swift 6.2 supports `.fileResourceIdentifierKey`. If it does not, `RecordStore` already falls back to a path-based key.
- The Ubuntu 24.04 libmpv 0.37 accepts every option in `MPVEngine.swift:33-37`.

### Risks

| Risk | Decision |
|---|---|
| The macOS runner cannot run the smoke tests, which leaves R7 unproven from Linux | U7 lands first on unchanged code. If it fails, stop and agree on a manual Mac check before merge (Goal Capsule). |
| Moving to Observation raises SwiftUI invalidation, and with it energy use, during playback | Position stays in its own observable (KTD6). The energy smoke test and pane-layout counts catch regressions (U6). |
| GLib callbacks retain or free Swift context incorrectly, causing use-after-free when a window closes | Signal and idle contexts are owned boxes released on source or handler destroy (U8). The GL context is freed in `unrealize` before the mpv handle (KTD9). U9 includes a manual close-during-playback check. |
| The bundled GTK conflicts with host Mesa or the Wayland protocol on newer distros | Host GL, EGL and Wayland stay unbundled per the excludelist (KTD10). The AE3 manual check runs on 26.04 as well as 24.04. |
| Distro libmpv 0.37 behaves differently from macOS's patched 0.42 | Linux uses only the options in `MPVEngine.swift:33-37`. The GPU-timer patch is a macOS diagnostic and not needed on Linux. Accepted. |
| The macOS migration and the Linux app grow the PR beyond comfortable review | Accepted (KTD12). Commits follow unit order so the history reads unit by unit. |

### Deferred to Implementation

- Exact names of the scheduler, environment and service protocols, and how much of `PlayerModel` is split into files within `PlayerPresentation`.
- Whether `ClipExportController` and `SubtitleWaveformProvider` get a thin protocol in the shared model or the clip/waveform state moves wholly into the macOS target. Decide when `PlayerModel` compiles without AppKit.
- The precise set of engine members smoke tests need to see as `public`.
- Whether X11 support needs a GLX code path in practice, or GTK4 on XWayland already runs on EGL.

---

## Implementation Units

| U-ID | Title | Key files | Depends on |
|---|---|---|---|
| U1 | Portable PlayerCore and host-split manifest | `Package.swift`, `Sources/PlayerCore/*` | — |
| U2 | Scheduler and platform environment | `Sources/PlayerCore/MainScheduler.swift`, `Sources/PlayerPresentation/` | U1 |
| U3 | PlayerEngine module and portable MPVBridge | `Sources/PlayerEngine/`, `Sources/MPVBridge/` | U2 |
| U4 | Shared playback preferences | `Sources/PlayerPresentation/PlaybackPreferences.swift`, `Sources/Player/PlayerPreferences.swift` | U2 |
| U5 | PlayerModel moves to PlayerPresentation | `Sources/PlayerPresentation/PlayerModel*.swift` | U2, U3, U4 |
| U6 | macOS adopts the shared layers | `Sources/Player/*` | U5 |
| U7 | macOS CI smoke job (land first) | `.github/workflows/ci.yml`, `scripts/smoke-test.sh` | — |
| U8 | GTK shim and Linux app shell | `Sources/CGtk4`, `Sources/CAdwaita`, `Sources/CEpoxy`, `Sources/PlayerGTK/` | U2 |
| U9 | Linux video surface | `Sources/PlayerGTK/VideoArea.swift` | U3, U8 |
| U10 | Linux player and history UI | `Sources/PlayerGTK/*` | U5, U9 |
| U11 | Linux platform services | `Sources/PlayerGTK/LinuxServices.swift` | U5, U8 |
| U12 | Linux build, CI and AppImage release | `scripts/*-linux.sh`, `.github/workflows/*`, `Support/linux/` | U10, U11 |

### U1. Portable PlayerCore and host-split manifest

**Goal:** `PlayerCore` compiles and passes its tests on Linux without changing macOS behavior.

**Requirements:** R1, R15 (partial), KTD2, KTD7, KTD8

**Dependencies:** none

**Files:**
- `Package.swift` — add swift-crypto, add the `#if os(Linux)` branch (shared targets for now), and `systemLibrary` `CMpv` with an `.apt(["libmpv-dev"])` provider
- `Sources/PlayerCore/RecordStore.swift`, `FinderTags.swift`, `IntroAnalysis.swift`, `IntroFingerprintLibrary.swift`, `IntroStore.swift`, `TVmazeHTTP.swift`, `PlaybackHistory.swift`
- `Sources/PlayerCore/ExtendedAttributes.swift` (new: the xattr wrapper)
- `Tests/PlayerCoreTests/ExtendedAttributesTests.swift` (new), `Tests/PlayerCoreTests/PlaybackHistoryTests.swift`, `Tests/PlayerCoreTests/BookmarkTests.swift`

**Approach:**
1. Replace the `import CryptoKit` lines with a `canImport` switch to `Crypto` (KTD8). Replace `import Darwin` with `Foundation` plus `Glibc` where needed (`kill`, `SIGKILL`, `errno`, `ENOATTR`→`ENODATA` on Linux).
2. Add one xattr wrapper used by `RecordStore` and `FinderTags`. Add an `attribute:` parameter to `RecordStore.init`, defaulting to the macOS name.
3. Guard `bookmarkData()` and `URL(resolvingBookmarkData:)` in `PlaybackHistory.swift:90-108` with `#if canImport(Darwin)`. On Linux, history entries resolve by path (KTD7).
4. `IntroAnalysis.analyze` delivers its completion on its own background queue instead of `DispatchQueue.main.async`. U5 moves the main-thread hop to the caller.
5. Guard `FinderTags` behind `#if os(macOS)`. Its callers are macOS-only.

**Patterns to follow:** existing injectable `directory:` parameters in `RecordStore.init` and `PlaybackHistoryStore.init`. Swift-testing style in `Tests/PlayerCoreTests/PlayerCoreTests.swift`.

**Test scenarios:**
- Writing a record and reading it back through the xattr wrapper returns the same bytes on the host filesystem, with a `user.`-prefixed name on Linux.
- Reading an attribute that does not exist returns nil instead of throwing, on both platforms.
- `RecordStore` constructed with a custom attribute name writes under that name and still writes the directory copy.
- On a filesystem where the attribute write fails, the record still loads from the directory copy. Simulate the failure with an injected attribute name the kernel rejects.
- The history store round-trips an entry without bookmark data, and resolves it by path when the file exists.
- SHA256 digests used by `IntroStore` and `TVmazeHTTP` cache keys match fixed expected hex strings, which proves CryptoKit and swift-crypto agree.

**Verification:** `swift test --filter PlayerCoreTests` passes on Linux. macOS CI `scripts/test.sh` passes with no test changes beyond the additions.

### U2. Scheduler and platform environment

**Goal:** Shared code has a way to hop to the main thread, schedule timers, and read platform paths, capabilities and services without naming a platform.

**Requirements:** R2, R5, KTD4, KTD7, KTD3

**Dependencies:** U1

**Files:**
- `Sources/PlayerCore/MainScheduler.swift` (protocol, cancellable token, coalescer helper). It lives in `PlayerCore` so `PlayerEngine` can use it without depending on `PlayerPresentation` (KTD1).
- `Sources/PlayerPresentation/PlatformEnvironment.swift` (storage locations, xattr name, `PlatformCapabilities`, service protocols: display-sleep, now-playing, credentials, reveal-in-file-manager, Finder progress, power source, file picking, window title)
- `Sources/PlayerCore/Testing/ManualScheduler.swift` (deterministic scheduler for tests, reachable from every test target)
- `Package.swift` — `PlayerPresentation` target and `PlayerPresentationTests` test target
- `Tests/PlayerPresentationTests/SchedulerTests.swift`

**Approach:** The service protocols are small and synchronous, with no-op default implementations, so Linux can supply only what v1 needs (R5). `PlatformCapabilities` holds booleans for intro detection, transcript extraction, episode ordering and Finder tracking (KTD3). The coalescer replaces Combine's `debounce` (KTD6).

**Test scenarios:**
- `ManualScheduler` runs a scheduled block only when advanced, in submission order.
- A repeating timer fires at each interval while advanced and stops after its token is cancelled.
- The coalescer collapses three submissions within the window into one call carrying the last value.
- The default no-op services can be called without effects or crashes.

**Verification:** `PlayerPresentationTests` pass on Linux and macOS.

### U3. PlayerEngine module and portable MPVBridge

**Goal:** The mpv client is a shared, protocol-fronted module. The render bridge compiles on both platforms.

**Requirements:** R4, KTD1, KTD4, KTD9

**Dependencies:** U2

**Files:**
- `Sources/PlayerEngine/MPVClient.swift` (moved from `Sources/Player/MPVEngine.swift:7-225`), `Sources/PlayerEngine/PlaybackEngine.swift` (protocol), `Sources/PlayerEngine/VideoRenderingQuality.swift` (moved), `Sources/PlayerEngine/PlayerError.swift`
- `Sources/PlayerEngine/Testing/FakePlaybackEngine.swift`
- `Sources/MPVBridge/MPVBridge.c`, `Sources/MPVBridge/include/MPVBridge.h`
- `Sources/Player/MPVEngine.swift` (keeps only `RenderWakeup`, `VideoView`, `VideoContainer`, `VideoSurface`)
- `Package.swift` — `PlayerEngine` target depending on `PlayerCore`, `CMpv` and `MPVBridge`. Linker settings stay on `MPVBridge`, as today: the OpenGL framework on macOS, and `GL` plus `epoxy` on Linux. `CEpoxy` is declared in the Linux branch (KTD2), so `MPVBridge`'s dependency list is built inside the `#if os(Linux)` branch.
- `Tests/PlayerPresentationTests/FakeEngineTests.swift`

**Approach:**
1. `PlaybackEngine` covers what `PlayerModel` uses today: the five callbacks, `set`/`setAsync`, `number`, `flag`, `command`, `list`, `tracks`, `path`, `playbackState`, `rendererReady` and `applyRenderingQuality`. Exact names are free.
2. `MPVEventWakeup` schedules its drain through `MainScheduler` instead of `RunLoop.main.perform(inModes: [.common, .modalPanel])` (KTD4). The macOS scheduler keeps `.common` plus `.modalPanel` so modal panels don't stall events.
3. `player_create_renderer` takes a proc-address callback. Include `<OpenGL/gl3.h>` on Apple and `<epoxy/gl.h>` elsewhere (KTD9).
4. Keep the members smoke tests read (`number`, `flag`, `set`, `renderedFrames`, `validateFrames`, `rendererReady`, `renderedVideo`, query counters) reachable from the `Player` target. Make them `public`, or `package` with tools-version ≥ 5.9.

**Patterns to follow:** the existing coalescing wakeup comment at `MPVEngine.swift:200-202` (never call mpv from its wakeup callback).

**Test scenarios:**
- The fake engine records commands and replays callbacks, which drives a `sample()`-style read of `time-pos`.
- Integration (CI only, where libmpv exists): `MPVClient` initializes with the default options, loads a generated test clip with `vo=null`, and reports a duration and track list through its callbacks once the scheduler is drained.

**Verification:** Both targets build on macOS CI and on Linux. macOS smoke tests that render frames still pass (U7).

### U4. Shared playback preferences

**Goal:** Playback settings needed on both platforms live in a pure, UserDefaults-backed observable in the shared layer.

**Requirements:** R2, R3, R10, KTD6

**Dependencies:** U2

**Files:**
- `Sources/PlayerPresentation/PlaybackPreferences.swift` (new): the `"playbackPreferences"` dictionary keys and `"trackPreferences"`
- `Sources/Player/PlayerPreferences.swift`: keeps appearance, themes, controller layout, TVmaze, Finder and PiP placement, and delegates playback keys to the shared object. The shared model reaches the TVmaze and Finder keys only through the `PlatformEnvironment` services that U5 names.
- `Tests/PlayerPresentationTests/PlaybackPreferencesTests.swift`

**Approach:** Storage keys and formats stay identical, so existing macOS settings load unchanged. The smoke-test preference suite (`PlayerPreferences.swift:130-134`) passes through to the shared object.

**Test scenarios:**
- A dictionary previously written by `PlayerPreferences` under `"playbackPreferences"` loads into `PlaybackPreferences` with the same values.
- Changing volume with `rememberVolume` on persists across a new instance on the same `UserDefaults` suite.
- Track preferences encoded by the old code decode with the new type.
- On Linux, values written to a named suite survive reconstructing the suite (covers the corelibs `UserDefaults` assumption).

**Verification:** Preference tests pass on both platforms. The macOS Settings tabs show the same values before and after (smoke test `--appearance` and track-preference smoke tests).

### U5. PlayerModel moves to PlayerPresentation

**Goal:** The player model is a shared `@Observable` with no AppKit, SwiftUI or Combine, driven through `PlaybackEngine`, `MainScheduler` and `PlatformEnvironment`.

**Requirements:** R2, R3, R5, R11, R12, KTD3, KTD4, KTD6, KTD7, KTD11

**Dependencies:** U2, U3, U4

**Files:**
- `Sources/PlayerPresentation/PlayerModel.swift` plus extension files per cluster (playback, tracks, history, subtitles, intro, bookmarks, clips)
- `Sources/PlayerPresentation/PlaybackProgress.swift` (Observation-based)
- `Sources/PlayerPresentation/PlaybackActivity.swift` (the power predicate from `PlaybackPowerController.swift:12-14`, plus callback lists)
- `Sources/PlayerPresentation/ControllerLayoutPlan.swift` (pure part of `ControllerLayout.swift:1-105`) and `HUDVisibility.swift` logic, if moving them keeps `scripts/test-pane-layout.sh` workable
- `Sources/PlayerPresentation/Formatting.swift` (`clockTime`, moved from `Sources/Player/PlayerModel.swift:1373`)
- `Sources/PlayerPresentation/HUDVisibility.swift`: timing logic as an `@Observable` driven by `MainScheduler`. SwiftUI animation and `HUDPresentation` stay in the macOS target. Update `scripts/test-pane-layout.sh` and `Support/PaneLayoutChecks.swift` to compile against the moved file.
- `Sources/Player/PlayerModel.swift` (removed in the commit that moves the model)
- `Tests/PlayerPresentationTests/PlayerModelPlaybackTests.swift`, `PlayerModelHistoryTests.swift`, `PlayerModelTracksTests.swift`, `PlaybackActivityTests.swift`

**Approach:**
1. Move the file, then swap dependencies one at a time:
   - `@Published` becomes `@Observable` properties.
   - `PassthroughSubject` and the Combine sinks become callback lists and scheduler-coalesced observation (KTD6).
   - The four `Timer`s become `MainScheduler` timers.
   - `NSOpenPanel` and `NSSavePanel` go behind the file-picking service.
   - `NSWorkspace` goes behind reveal-in-file-manager.
   - `NSApp.windows` title writes go behind the window-title service.
   - `FinderTracking` goes behind the Finder-progress service.
   - `PowerSourceMonitor` goes behind a power-source service.
   - `UTType` file-type filtering moves into the macOS file-picking service. The model passes plain extension lists.
   - The model's reads of macOS-only preferences go through `PlatformEnvironment`. The Finder tag and comment subscription moves into the macOS Finder-progress adapter. TVmaze episode-order reads go through an episode-ordering service, which on macOS reads `PlayerPreferences` and on Linux is a no-op. The intro cache directory comes from the environment (KTD7).
   - `IntroAnalysis.analyze` completions arrive on a background queue (U1). The model hops them to the main thread through `MainScheduler`.
2. `RecordStore()` at `:34` and `:137` takes locations from the environment (KTD7).
3. Calls into deferred features check `PlatformCapabilities` first. These are intro and outro detection from track activation and `sample()`, transcript loading from subtitle activation, and episode ordering (KTD3).
4. SF Symbol names used for indicators stay strings. Each platform maps them to its own icons.
5. Subtitle-appearance property sets (`sub-outline-size`, `sub-border-style`, from `applySubtitleAppearance`) need mpv 0.38 or later. They are skipped when a `PlatformCapabilities` subtitle-styling flag is off, which it is on Linux v1.

**Execution note:** Keep macOS CI green on every commit by swapping dependencies while `PlayerModel` is still in `Sources/Player`. Move the file last.
1. Each non-view swap from step 1 lands as its own commit inside the `Player` target: timers, panels, services, Combine sinks to callbacks, and preference reads.
2. The switch from `ObservableObject` to `@Observable` lands in the same commit as U6's view updates, because the two cannot compile apart.
3. The file moves to `PlayerPresentation` once its only dependencies are `PlayerCore`, `PlayerEngine` and `PlayerPresentation` types. The members the macOS views and smoke tests use are declared `package`.

**Patterns to follow:** cluster map and line ranges in the repo research. Closure-based engine wiring at `PlayerModel.swift:413-421`.

**Test scenarios:**
- Happy path: opening a file calls `loadfile` on the fake engine, and once `onFileLoaded` fires, `loaded`, `duration` and `tracks` reflect the fake's values.
- Covers AE1. A record at 750 s for the opened file makes the model seek to 750 s after load. Saving at a new position writes a record that a fresh `RecordStore` reads back.
- Pausing stops the sampling timer, and resuming restarts it. Verify by advancing `ManualScheduler` and counting `time-pos` reads.
- Choosing subtitle track "off" sends `sid=no`. Choosing an audio track sends `aid`, and with intro detection disabled, no detection job starts.
- The history list groups two files from the same folder under one entry with the latest first, and `continueWatching` opens the last-played file.
- Playback activity reports active only when loaded, not paused and a video track exists, and notifies callbacks on each transition (covers AE2 at the model level).
- `showHistory` saves the current position and resets the session state.
- Edge case: opening a file that the fake engine rejects through `onEnd(error:)` leaves the model unloaded with a notice and no history entry.
- With the subtitle-styling capability off, loading a file sends no `sub-outline-size` or `sub-border-style` set to the fake engine.

**Verification:** `PlayerPresentationTests` pass on Linux and macOS. macOS CI is green on every U5 commit, including the move.

### U6. macOS adopts the shared layers

**Goal:** The macOS app runs on `PlayerPresentation` and `PlayerEngine` with every feature intact.

**Requirements:** R5, R6, R7, AE4, KTD6

**Dependencies:** U5

**Files:**
- `Sources/Player/PlayerApp.swift`: builds the `PlatformEnvironment` with macOS services and the RunLoop scheduler. Its smoke-test code adapts to the new members.
- `Sources/Player/MacServices.swift` (new): adapters for `PlaybackPowerController`, `MediaRemoteController`, `AppCredentialStore`, `FinderTracking`, `PowerSourceMonitor`, `NSOpenPanel`/`NSSavePanel` and `NSWorkspace`
- Views using `@ObservedObject var model`: `ContentView.swift`, `HistoryView.swift`, `EpisodeSidebar.swift`, `ClipExportView.swift`, `JumpToTimeView.swift`, `NextFilePromptView.swift`, `ShortcutSheet.swift`, `PictureInPicture.swift`, `FullscreenControls.swift`, `PlaybackTitlebar.swift`, `PlaybackSlider.swift`, `SubtitleTranscriptView.swift`, `VisualSubtitleTimeline.swift` and the rest that bind the model
- `*SmokeTest.swift` files, `scripts/test-pane-layout.sh`, `Support/PaneLayoutChecks.swift`

**Approach:**
1. Views switch `@ObservedObject` to plain stored models or `@Bindable` for `$model.x` bindings. `.onReceive(model.$x)` becomes `.onChange(of:)`.
2. Controllers that combined publishers subscribe to `PlaybackActivity` and model callbacks instead (KTD6).
3. Update `scripts/test-pane-layout.sh` paths for any file U5 moved.
4. Leave PlayerPreferences' AppKit appearance code in place.

**Execution note:** Mechanical and wide. Lean on the existing smoke tests and the pane-layout check as the regression proof, because the macOS target has no unit tests.

**Test scenarios:**
- Covers AE4. Every smoke-test variant in the README's testing section passes on the macOS runner (U7), including the interaction test that reads the `com.carlos.player.playback` xattr.
- `scripts/test-pane-layout.sh` reports the same rebuild and measurement counts as on `main`.
- The energy smoke test stays within its existing thresholds. Observation must not raise per-tick view invalidation above the `PlaybackProgress` baseline.

**Verification:** macOS CI is green on build, `scripts/test.sh`, pane-layout and the U7 smoke job.

### U7. macOS CI smoke job

**Goal:** CI proves R7 on every push, so the Linux-based implementer can see macOS regressions.

**Requirements:** R7, R15, AE4

**Dependencies:** none. It is the first commit on the branch, so it records a baseline on unchanged code before U1–U6 land.

**Files:** `.github/workflows/ci.yml`, `scripts/smoke-test.sh` (only if it needs a runner-specific tweak, such as skipping display-only checks the runner cannot satisfy)

**Approach:** Add a `macos-15` job after the build that runs the smoke-test variants. Upload `result.json` files as artifacts on failure. Land this unit first in the branch's history, to confirm the runner can run the smoke tests against unchanged code. If it cannot, stop (Goal Capsule stop condition).

**Test expectation:** none — CI configuration. Its proof is the job passing on the baseline commit.

**Verification:** The job passes on the first commit of the branch, before any migration.

### U8. GTK shim and Linux app shell

**Goal:** A Linux executable starts an `AdwApplication`, shows a window, and runs shared code on the GLib main loop.

**Requirements:** R6, R14, KTD2, KTD4, KTD5

**Dependencies:** U2

**Files:**
- `Sources/CGtk4/{module.modulemap,shim.h}`, `Sources/CAdwaita/...`, `Sources/CEpoxy/...`
- `Sources/PlayerGTK/main.swift`, `Sources/PlayerGTK/GTK/Signals.swift`, `Sources/PlayerGTK/GTK/Casts.swift`, `Sources/PlayerGTK/GLibScheduler.swift`, `Sources/PlayerGTK/ObservationBridge.swift`
- `Package.swift`: the Linux branch adds `PlayerGTK` (product `Player`) and the system libraries with apt providers
- `Tests/PlayerGTKTests/GLibSchedulerTests.swift`

**Approach:**
- `GLibScheduler` implements `MainScheduler` with `g_idle_add`/`g_timeout_add` and cancels through `g_source_remove`. Its context box stays retained until the source is destroyed.
- `ObservationBridge` re-arms `withObservationTracking` through the scheduler and coalesces changes per main-loop iteration (KTD6).
- The application id is reverse-DNS and matches the `.desktop` file in U12.

**Patterns to follow:** makoni/swift-adwaita's `CAdwaita` system-library layout. Its notes on concurrency under GTK.

**Test scenarios:**
- A block scheduled with `GLibScheduler` runs when a `GMainContext` iteration is pumped in the test, and does not run before.
- A cancelled timeout never fires.
- The observation bridge applies the latest value once after two quick property changes in the same iteration.

**Verification:** `swift build` on Linux produces `Player`. Running it opens an empty libadwaita window under Wayland.

### U9. Linux video surface

**Goal:** mpv renders video inside a GtkGLArea under Wayland and X11.

**Requirements:** R4, R9, KTD9

**Dependencies:** U3, U8

**Files:** `Sources/PlayerGTK/VideoArea.swift`

**Approach:** Follows KTD9 step by step. Set `auto-render` to false and render on demand. Request desktop GL 3.2 core with ES disallowed. If GL realization fails (VMs, headless), show an error in the window instead of crashing. Render size is logical size times the scale factor.

**Patterns to follow:** Celluloid's `celluloid-view.c` and `celluloid-mpv.c` (KTD9). The macOS `VideoView` lifecycle in `Sources/Player/MPVEngine.swift` (create the renderer after the context exists, set `rendererReady`, free before the handle).

**Test expectation:** none automated. GL needs a display, and Linux GUI smoke tests are out of scope. Proof is manual: a 1080p H.264 MKV and a VP9 WebM play without tearing at 100% and 200% scaling on GNOME Wayland, and under `GDK_BACKEND=x11`. Closing the window during playback exits cleanly with no crash or GL error.

**Verification:** Those manual checks pass on the owner's machine.

### U10. Linux player and history UI

**Goal:** The minimal Linux player: home history list, playback controls, track menus, open by dialog, drag and drop or command line, and fullscreen.

**Requirements:** R8, R9, R10, R12, AE1

**Dependencies:** U5, U9

**Files:**
- `Sources/PlayerGTK/MainWindow.swift` (an `AdwNavigationView` or stack switching between history and player)
- `Sources/PlayerGTK/HistoryPage.swift`, `Sources/PlayerGTK/PlayerPage.swift`, `Sources/PlayerGTK/ControlsBar.swift`
- `Sources/PlayerGTK/TrackMenus.swift`, `Sources/PlayerGTK/OpenFile.swift` (`GtkFileDialog`, `GtkDropTarget`, `GApplication` open handler)
- `Sources/PlayerGTK/Shortcuts.swift`

**Approach:**
1. Bind every widget through `ObservationBridge` to `PlayerModel` and `PlaybackProgress`.
2. The controls bar has play/pause, a seek scale with elapsed/duration, volume and mute, an audio menu, a subtitle menu with "Off", and a fullscreen toggle.
3. Keyboard shortcuts:
   - space toggles play/pause;
   - left/right seek;
   - up/down change volume;
   - M mutes;
   - F toggles fullscreen;
   - Esc leaves fullscreen;
   - Ctrl+O opens a file;
   - Alt+Left returns to history.
   Playback shortcuts go through a window-level `GtkShortcutController` in the capture phase. They yield to a focused popover or text entry, so a key never triggers both a shortcut and the focused control. Icon-only buttons get tooltips and accessible labels.
4. The player page's header bar has a back button. It and Alt+Left call the shared `showHistory`, which saves position before returning home.
5. In windowed mode the controls are a bar below the video. In fullscreen they overlay the bottom of the video and hide, together with the cursor, after 3 seconds of inactivity, matching macOS. They stay visible while hovered, while scrubbing, or while a menu is open. Pointer motion or any key press reveals them.
6. History cards show folder, last file, progress and a resume action, but no thumbnails (R12). An empty history shows an `AdwStatusPage` with an "Open file" action. A card whose file no longer exists at its path shows "File not found" and disables resume.
7. When a file finishes, the shared next-file prompt shows as an `AdwBanner` on the player page with "Load next" and "Back to history", so the model never waits on a prompt with no view.
8. Use the `G_APPLICATION_HANDLES_OPEN` flag so a command-line path, or a file opened from a file manager, opens the media (R8).

**Test scenarios:**
- Model-level (in `PlayerPresentationTests`, already covered by U5): open, seek, track choice, history grouping.
- Manual: opening a file through each of the three entry points starts playback.
- Manual: reopening a file resumes at its saved position (AE1).
- Manual: the subtitle menu lists embedded tracks and "Off" removes subtitles.
- Manual: the history page lists the last played files grouped by folder, and the resume action continues playback.
- Manual: dropping a non-media file shows a notice and changes nothing.
- Manual: the back button and Alt+Left return to history, and reopening the file resumes where it stopped.
- Manual: finishing a file shows the next-file banner, and both actions work.
- Manual: an empty history and a history entry whose file was moved show their specified states.
- Manual: with the play button focused, space toggles playback once.

**Verification:** The manual checklist above passes on Ubuntu 26.04 GNOME Wayland.

### U11. Linux platform services

**Goal:** The Linux implementations of the R5 services, the XDG storage locations, and display-idle inhibition.

**Requirements:** R5, R11, R13, AE2, KTD7, KTD11

**Dependencies:** U5, U8

**Files:**
- `Sources/PlayerGTK/LinuxServices.swift`: idle inhibitor via `gtk_application_inhibit`, window title, file picking, and no-op reveal-in-file-manager, credential, now-playing, Finder, episode-ordering and power-source services. No Linux v1 view reveals files, so reveal stays a no-op (R5).
- `Sources/PlayerGTK/LinuxEnvironment.swift`: XDG locations, `user.406labs.player.playback`, and capabilities with deferred features off
- `Tests/PlayerGTKTests/LinuxEnvironmentTests.swift`

**Approach:** The inhibitor subscribes to `PlaybackActivity` (KTD11), inhibits on active and releases the cookie on inactive and on shutdown. The data directory is created on first use.

**Test scenarios:**
- With `XDG_DATA_HOME=/tmp/x`, the environment's record directory is `/tmp/x/Player/Playback`. With it unset, it is `~/.local/share/Player/Playback`.
- A relative `XDG_DATA_HOME` is ignored, as the XDG spec requires.
- Capabilities report intro detection, transcript extraction, episode ordering and Finder tracking as off.
- Manual, covers AE2: with a 1-minute idle delay, the screen stays on during playback and blanks about a minute after pausing. `gnome-session-inhibit --list` shows the inhibitor only while playing.

**Verification:** Environment tests pass. The AE2 manual check passes.

### U12. Linux build, CI and AppImage release

**Goal:** One script builds Player on Linux, CI builds and tests it, and tagged releases attach an AppImage.

**Requirements:** R14, R15, R16, AE3, KTD10

**Dependencies:** U10, U11

**Files:**
- `scripts/build-linux.sh`, `scripts/test-linux.sh`, `scripts/package-appimage.sh`
- `Support/linux/app.player.Player.desktop`, `Support/linux/player.svg` (or a PNG rendered from the existing icon)
- `.github/workflows/ci.yml` (new `linux` job), `.github/workflows/release.yml` (new `linux-appimage` job attaching to the same release)
- `README.md` (Linux build and download sections)

**Approach:**
- `build-linux.sh` checks pkg-config for `gtk4`, `libadwaita-1`, `mpv` and `epoxy`, prints the apt line when missing, and builds in release mode.
- `test-linux.sh` runs `swift test`.
- Packaging follows KTD10. Name the asset `Player-<version>-Linux-x86_64.AppImage`.
- The release body gains Linux download and minimum-distro lines next to the macOS ones.
- The README gets a Linux section under Download and under Build from source, and its "macOS-only" opener changes to name both platforms.

**Patterns to follow:** `scripts/package-release.sh` (version argument, `dist/` output, post-package self-check). `release.yml`'s tag trigger and asset upload.

**Test scenarios:**
- CI: the Linux job builds `Player`, runs `PlayerCoreTests`, `PlayerPresentationTests` and `PlayerGTKTests` in the `swift:6.2-noble` container, and fails if any fail.
- Packaging self-check: the AppImage runs `--version` with `APPIMAGE_EXTRACT_AND_RUN=1` in a clean `ubuntu:24.04` container without libmpv installed (covers the start-up half of AE3).
- Manual, covers AE3: on a fresh Ubuntu 24.04 or 26.04 VM with no mpv or ffmpeg, the downloaded AppImage launches and plays an MKV.

**Verification:** A test tag on a fork, or a draft release, produces both the `.dmg` and the AppImage. The manual AE3 check passes.

---

## Verification Contract

| Gate | Command / check | Where | Proves |
|---|---|---|---|
| Core tests | `scripts/test.sh` (macOS), `scripts/test-linux.sh` (Linux) | CI both | R1, R2, R3 model behavior |
| Pane layout | `scripts/test-pane-layout.sh` | macOS CI | R7 |
| Smoke tests | `scripts/smoke-test.sh` variants listed in README Testing | macOS CI (U7) | R7, AE4 |
| macOS build | `scripts/build-app.sh` | macOS CI | R6, R7 |
| Linux build | `scripts/build-linux.sh` | Linux CI, owner's machine | R6, R14 |
| AppImage | `scripts/package-appimage.sh <version>` plus self-check | release workflow | R16, AE3 |
| Manual Linux | U9, U10 and U11 manual checklists | Ubuntu 26.04 GNOME Wayland | R8–R13, AE1, AE2 |

The implementer works on Linux, so macOS gates are observed through GitHub Actions on each push. Do not mark a macOS-affecting unit done until its CI run is green.

---

## Definition of Done

- Every unit's Verification holds, and every gate in the Verification Contract is green on the final commit of the branch.
- No macOS feature listed in `README.md` was removed or disabled. Smoke-test checks were not weakened to pass.
- Shared modules (`PlayerCore`, `PlayerEngine`, `PlayerPresentation`) contain no `import AppKit`, `SwiftUI`, `Combine`, `UniformTypeIdentifiers`, `CryptoKit` (except under `canImport`), and no direct `DispatchQueue.main`, `RunLoop.main` or `Task { @MainActor }`.
- README documents the Linux download, source build and the Ubuntu 24.04 minimum.
- Code from abandoned approaches is removed from the diff, along with temporary diagnostics and debugging scripts.
- The branch is pushed and one PR into `main` is open with CI green.
