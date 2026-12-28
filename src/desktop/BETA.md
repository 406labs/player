# Player 1.0 release qualification

[Issue #33](https://github.com/406labs/player/issues/33) · 14 December 2026

[Player 1.0.0](https://github.com/406labs/player/releases/tag/v1.0.0) is the first stable Qt release. All five [platform builds](https://github.com/406labs/player/actions/runs/49318626970) passed, and the six published packages matched the tested SHA-256 digests. The builds have no publisher signature. Use the side-by-side Mac package to keep the original app installed. A fresh Mac or Linux profile offers to copy existing data on first launch. Keep the original profile for rollback.

The earlier beta checks below used an Apple M4 Pro, Windows 11 Pro ARM64 in UTM and Ubuntu 26.04 ARM64 in UTM. The [parity audit](PARITY.md) records the original differences.

The follow-up against `da2dcf0` covers the effective software rendering profile, keeping recent waveform ranges during pan and zoom, pausing on a trim press and cancelling a running export. The Qt clip editor already refreshes its subtitle choices in `ClipExport::prepare` each time a new edit starts. Run the normal packaged checks and repeat the headless smoke test with `PLAYER_QT_SOFTWARE_VIDEO=1` on a GPU host to exercise both rendering paths.

Run commands from `src/desktop`. [Setup and dependencies](README.md#try-it) include separate instructions for each host.

## 1. Stability

### Software subtitle rendering

One macOS RC1 run hit mpv’s `mark_rect` assertion during the software playback stress test. The retry passed. The direct ASS drawing path assumes the subtitle bitmap fits the current frame. On software video, Player now requests mpv’s RGBA path, which clips bitmaps to the destination. Hardware rendering keeps its existing behavior.

The regression test checks the active mpv option and counts visible subtitle pixels on the first frame after shrinking and enlarging a paused two-line cue. On Apple silicon, 348 software and 347 hardware playback checks passed. A five-minute software run completed 54 cycles and 324 Settings switches. The original assertion has not been reproduced locally.

### Ubuntu virtual GPU regression

For [#27](https://github.com/406labs/player/issues/27), build GTK Player from the [archived source](https://github.com/406labs/player/blob/v1.0.0/docs/development.md#reproducing-the-original-swift-apps), install Weston, FFmpeg, mpv and the D-Bus command-line tools, then run as the guest desktop user with access to the render node.

```sh
bash probe-wayland.sh --headless /path/to/Player /path/to/mpv
PLAYER_QT_SOAK_SECONDS=100 bash smoke-wayland.sh /path/to/player-qt
```

The first command uses a private Weston display, session bus and generated MP4s. It checks the standalone mpv playlist and GTK playback with the default driver and again with Mesa software rendering. A failed run leaves the logs for diagnosis. The second runs the packaged Qt Settings and playback tests on a separate compositor.

On Ubuntu ARM64 in UTM with virgl, both mpv 0.41 and the GTK build from `7904550` completed the two modes. GTK rendered the first video, paused, resumed, switched files six times and shut down. Qt beta.3 selected software video on virgl and passed 19 cycles with a longest tick of 247 ms. The original fence stall remains unexplained. A private compositor does not cover every desktop compositor or kernel interaction.

If GTK stalls, try `LIBGL_ALWAYS_SOFTWARE=true GSK_RENDERER=cairo Player` for that process only. CPU load may increase. Qt already renders video in software on virgl while using OpenGL for the UI. To test Qt with Mesa software rendering throughout, launch it with `LIBGL_ALWAYS_SOFTWARE=true`.

After beta.2, the Mac package built with Homebrew mpv passed all 11 CTest suites and 333 headless playback checks. The build using the Swift app’s patched mpv passed the same checks and a 94-second stress run with 14 cycles, 84 Settings switches and a longest tick of 634 ms. A separate forced software video run passed 333 checks. The table below records the earlier beta baseline.

| Host | CTest | Packaged playback checks | Separate Settings test |
| --- | --- | --- | --- |
| macOS | 11 passed | 328 passed | Offscreen only |
| Ubuntu | 8 passed | 327 on Xvfb, 315 on Wayland | Private Wayland compositor, 106 hovers, 126 video swaps and two additional file descriptors |
| Windows | 8 passed | 327 passed | Private desktop, 228 page switches and nine reopens, longest gap 135 ms |

The packaged checks used beta.1 on Mac and Ubuntu and a local beta.2 build on Windows. Both Windows versions passed CTest. Wayland omits 12 absolute window placement checks. Both VMs used CPU video rendering. The Mac exercised hardware video acceleration.

Earlier packages passed a 90-second stress run. The longest test ticks were 658 ms on macOS, 245 ms on Ubuntu and 676 ms on Windows. These runs did not reproduce the reported freezes. The longer results below are from earlier builds.

Run a one-hour test with generated media and temporary settings. The script supplies `--headless`. For Linux, prefix the command with `xvfb-run -a` or use an isolated display. On Windows use the MSYS2 shell and a Windows path for the log.

```sh
PLAYER_QT_STALL_LOG="$PWD/stalls.log" PLAYER_QT_SOAK_SECONDS=3600 \
  bash smoke.sh /absolute/path/to/player-qt
```

Each cycle changes episode, seeks, checks a settled preview and four resize widths, selects eight shared Settings pages, then enters and leaves fullscreen and PiP. [PlaybackSoak.h](PlaybackSoak.h) checks playback advancement, image orientation, UI ticks and file descriptor or handle growth. Each line reports resident memory at the same point in the cycle. A tick of at least two seconds fails the run. So do more than 128 extra descriptors or handles after warm-up, unless the count is back under that limit within five more cycles. The log then says that there was a spike. It also shows every step of 64 or more in any cycle. On Windows it adds which kinds of handles changed, and which other processes changed at the same time. There, registry keys for file and link types are logged but don't count towards the limit, because GLib leaks some whenever an app is installed or changed (#369). Growth in eight cycles in a row still fails. Review memory values separately. A passing run does not prove absence of leaks.

The corrected one-hour runs all passed. These used the build immediately before the per-file save timer fix and performance instrumentation. The shorter tests below used the updated packaged executables.

| Host | One-hour cycles | Settings selections | Longest test tick | Updated preview |
| --- | ---: | ---: | ---: | --- |
| macOS | 596 | 3,576 | 1,234 ms | 164 cycles in 20 minutes |
| Ubuntu | 667 | 4,002 | 609 ms | 227 cycles in 20 minutes |
| Windows | 596 | 3,576 | 1,274 ms | 157 cycles in 15 minutes |

The one-hour runs held 20 descriptors on macOS and 17 on Linux. Windows varied between 1,011 and 1,032 handles. From the midpoint to completion, Ubuntu resident memory went from about 375 to 378 MiB. Continue watching it across longer real-media sessions. The test tick includes synchronous offscreen rendering and image readback, so it cannot measure interactive input latency. The separate Windows test recorded a maximum gap of 146 ms on the extracted preview.

Earlier attempts exposed a 2.169 s gap during a Windows episode change and a 2.961 s gap on macOS with Settings closed. The original test loop retained deferred deletions. The corrected loop dispatches them between frames, as the application's main event loop does. Discard the earlier memory measurements. The successful repeats leave the cause of the two pauses unresolved. [Watchdog logs](README.md#windows-11-arm64-in-utm) are opt-in, local heartbeat samples. They do not contain crash stacks. Capture a native trace for any new freeze.

## 2. Feature parity

Use the [current audit](PARITY.md#implementation-update) and the [Swift comparison procedure](README.md#checking-each-port-against-macos). The original gap list in that audit describes an earlier build.

The bottom sync drawer supports a second alignment point, reset and SRT or ASS export. The right sidebar stays disabled. The automated checks cover compact layouts and styled ASS timing. Additional probes verified the macOS menu guards offscreen and the Linux MPRIS interface on a private bus.

A public TVmaze query returned ten results. The anonymous OpenSubtitles formats request returned HTTP 200. The Mac credential store created, updated and deleted a disposable entry under a separate service name. Finder tag tests used temporary files. Account downloads, Finder comment automation and real desktop key delivery are still unverified.

The local audio check found nine openings and three endings in ten episodes of one season, matching the Swift count. A seventh episode still had no match. Three standalone episodes from other series produced openings with the copied fingerprint library. The reported 0:44–2:14 opening offered skipping at 43.83 seconds and ended at 134.02 seconds. A separate Mac regression test switched between two language tracks to check cache isolation.

- A VideoToolbox decoder change could silently swallow the first previous-frame command. The Mac waits for playback to restart before stepping. Seeking or resuming cancels the pending command.
- A periodic save inherited from the last file could replace the completed position just after restart. The timer now starts with each file and resets after saving. The test checks the timer during a file change.
- Focused waveform and clip controls consume arrow keys for precise adjustments. Escape cancels subtitle dragging. The shortcut sheet describes fine and scoped changes. Held transport and episode keys no longer repeat F8, P, N, F7 or F9.
- Watch for focus and accessibility with a real window manager, screen reader, inactive PiP and multiple displays. Exercise actual media keys, power-source changes, credential prompts, Finder automation on macOS and live online services independently. Automated service tests use fixtures.

## 3. Performance

Build the [archived Swift reference](https://github.com/406labs/player/blob/v1.0.0/docs/development.md#reproducing-the-original-swift-apps) in a separate checkout. Set `SWIFT_PLAYER` to the path of its release executable. For a like-for-like comparison, set Qt’s CMake options `MPV_LIBRARY` and `MPV_INCLUDE_DIR` to the patched libmpv library and headers from that checkout’s `.build/vendor/mpv/install` tree.

```sh
ffmpeg -nostdin -loglevel error -f lavfi -i 'testsrc2=size=1280x720:rate=24:duration=70' \
  -c:v libx264 -threads 3 -preset veryfast -pix_fmt yuv420p fixture.mp4
python3 compare-macos.py "$SWIFT_PLAYER" \
  'build/Player Dev.app/Contents/MacOS/Player Dev' fixture.mp4
```

The script alternates the launch order over three pairs. It checks VideoToolbox decoding and a 2240 × 1440 video surface, uses Efficient settings and samples process CPU time for 20 seconds after warm-up. Memory is resident size at the end of each sample. Swift counts frames between periodic snapshots. Qt counts for an extra two seconds so the last CPU sample precedes exit. Both use libmpv new-frame flags and drop counters.

With the VMs stopped, both implementations sustained about 24 fps and reported zero render or decoder drops over three runs each. Median resident memory was 155.7 MiB for Swift and 180.6 MiB for Qt. Process CPU medians were 13.34% and 14.04% of one core respectively. The CPU ranges overlapped. The sample is too small to rank efficiency.

This is a synthetic video-only playback test. Compare idle wakeups, hover response, audio, high-resolution media, actual onscreen frame pacing, GPU time and energy use on physical hardware before making a performance or battery claim.

On 13 December, a 3840 × 2160 fixture and an episode ran for 15 seconds each using VideoToolbox at a 2240 × 1440 offscreen surface. Qt reported 24.00 and 23.98 fps respectively with zero render or decoder drops.

## 4. Data migration

On macOS or Linux, supply a private directory containing copies named `Preferences.plist`, `History.json` and `Playback/`. Never put those copies in source control. The check uses a temporary Qt profile, bypasses the player and reports counts without media names.

```sh
'build/Player Dev.app/Contents/MacOS/Player Dev' --headless --check-migration "$copies"
```

The beta.3 Mac rehearsal decoded and re-encoded 1,324 playback records without semantic differences. All eight recent files passed the Qt save and reload check. Two custom themes were read. Import and rollback in a temporary profile restored the preexisting settings. Source checksums were unchanged.

The [first-launch importer](README.md#first-launch-and-rollback) detects the Mac or GTK profile and requests permission before making a private snapshot. A pending journal triggers recovery before the next interactive launch. The opt-in [profile importer](README.md#trying-a-copy-of-swift-data) accepts paired palettes and legacy single-palette skins, preserves pending color edits and global track choices, fills missing Qt keys and omits external services and credentials.

On macOS, beta.4 resolves Finder bookmarks without prompting or mounting volumes. It keeps the original path when resolution fails. A replacement at the old path can still prevent tracking a move. [Migration tests](MigrationTests.cpp) exercise a same-volume rename, deduplication, invalid input, duplicate imports, an offline file, partial writes, later playback saves and rollback with edited history. Physical volume changes and interruptions during live upgrades still need coverage. Keep backups before trying an import.

## 5. Distribution

[qualify.sh](qualify.sh) configures a Release build, runs CTest, stages a local preview, checks it headlessly and verifies the generated SHA-256 manifest. Use a fresh output directory. Set `PLAYER_QT_SOAK_SECONDS` to append a longer test. The script leaves installation and publishing to a separate process.

```sh
bash qualify.sh build preview
```

What this builds is [Player Dev](README.md#try-it), with the badged icon. Further arguments go to CMake, and the workflow adds `-DPLAYER_DEV_BUILD=OFF` on Windows and Linux so that its packages are Player. On macOS the staged bundle is always Player Dev.app, and [prepare-successor-mac.sh](update/prepare-successor-mac.sh) makes Player.app from it.

- macOS needs Homebrew Qt including QtSvg, macdeployqt, FFmpeg with development headers and Python 3.9+. On a macOS newer than 15 it also needs [an installed release of Player](README.md#macos-development-app). The build [bundles Qt, libmpv, FFmpeg and FFprobe](bundle-macos.py). The [staging script](stage-macos.sh) checks the linked libraries inside the bundle, signs the sandboxed Quick Look extension and the app, and creates a ZIP. The preview is for local testing. Developer ID signing and notarization remain open.
- Ubuntu needs `dpkg-dev`, `file`, Xvfb and xauth. CPack uses `file` to identify binaries before scanning their shared library dependencies for the DEB. The test extracts the package and runs it under Xvfb. A simulated install resolved dependencies in the Ubuntu test VM. Set `PLAYER_QT_TEST_WAYLAND=1` with Weston and an accessible render node for the separate Wayland run. The workflow also installs the DEB with its declared dependencies in a clean Ubuntu container, validates the desktop entry, runs headless playback under Xvfb and removes the package.
- Windows uses MSYS2 CLANGARM64 with LLVM tools and Mesa. [Staging](stage-windows.sh) bundles Qt modules and runtime DLLs, tests with a restricted PATH and produces an unsigned ZIP. Extract the whole folder. Use `Player-VM.cmd` for llvmpipe in UTM. The ordinary executable uses the platform default. The package keeps Mesa under the software-specific filename to avoid shadowing the system OpenGL library.

### File manager checks

For [#80](https://github.com/406labs/player/issues/80), use two visually distinct clips each in MP4, MKV and AVI, a short portrait clip, a corrupt video, and MP3 and FLAC files with and without covers. In both icon and list views, turn previews on and off. Assign one video type and one audio type to another app, then switch them back. Check the same files without editing them. A visible badge should follow the default, appear only once and leave the image easy to see.

ARM64 test results and remaining visual checks

- **Ubuntu 26.04** produced video frames and embedded covers, and skipped files without artwork. Files 50 showed Player badges on two MP4 previews. In the grid, 48 × 27, 96 × 54 and 168 × 94 previews had 18, 23 and 32 pixel badges respectively. All dimensions are in GTK logical pixels. The live Ubuntu session showed both badges in the lower-right corner at medium zoom. List view keeps the native layout. The packaged extension passed default-app changes with temporary GIO settings.
- **Windows 11** returned frames for both sets of clips, FLAC artwork and an MP3 tagged as a front cover. The same MP3 with a different picture tag returned no image. Explorer showed a single Player icon over the bottom-right corner of MKV and AVI thumbnails. Check switching the default app in Explorer separately.
- **macOS 27.0.1** showed full-size MKV, AVI, WebM and MP4 frames in Finder icon view after Launch Services registered the app and its Quick Look extension. Check that the frame fills the thumbnail on Retina displays. Earlier standalone Quick Look requests used the built-in provider for MKV, AVI and FLAC. The decoder passed the FLAC artwork test, but Finder provider selection for FLAC still needs verification.

### Packaging updates

On Windows, [prepare-msi.ps1](update/prepare-msi.ps1) builds the MSI from the qualified portable folder with WiX Toolset v5. [qualify-msi.ps1](update/qualify-msi.ps1) then runs these steps on each Windows runner:

1. Installs an older per-user package.
2. Upgrades it with the in-app updater's [windows-msi.ps1](update/windows-msi.ps1), after that script rejects a bad checksum.
3. Uninstalls it.
4. Installs and uninstalls the package for all users.

Each step checks the files, every registry value against the generated `Registration.wxs`, the Start menu shortcut and its AppUserModelID, and the Settings → Apps entry. After each uninstall it checks for leftovers.

[prepare-appimage.sh](update/prepare-appimage.sh) builds the AppImage in the oldest Ubuntu each architecture supports, whose glibc sets the oldest distribution it runs on: Ubuntu 22.04 for x64 and 24.04 for ARM64, because Qt's own ARM64 binaries need glibc 2.38. It uses Qt's own binaries and builds mpv, FFmpeg, libplacebo, dav1d, chromaprint, libdisplay-info and libva from pinned sources. Ubuntu's are too old for mpv, and Ubuntu's libva can't load newer distributions' video drivers. FFmpeg links the same libraries as Ubuntu's own FFmpeg, and the script also builds the ones 22.04 lacks: librist, libjxl with Highway, and libvpl on x64. It leaves out Vulkan, rav1e and PocketSphinx, which need a newer Ubuntu or Rust. mpv compiles against newer Wayland headers but runs with the system's libwayland, and the qualify script checks every function the AppImage calls. To build and check it locally from the repository root:

```sh
docker run --rm -v "$PWD:/player" -w /player/src/desktop ubuntu:22.04 bash update/prepare-appimage.sh dist  # x64
docker run --rm -v "$PWD:/player" -w /player/src/desktop ubuntu:24.04 bash update/prepare-appimage.sh dist  # ARM64
```

That AppImage is Player Dev. The workflow appends `-DPLAYER_DEV_BUILD=OFF`, and then checks that the released AppImage and DEB carry the launcher exactly as checked in. To reuse the libraries it builds from source, mount a folder and name it in `APPIMAGE_DEPS`, for example `-v "$HOME/appimage-deps:/opt/appimage-deps" -e APPIMAGE_DEPS=/opt/appimage-deps`. Empty the folder after changing the script. `APPIMAGE_CCACHE` names a ccache folder the same way, for Player's own compiled objects. The workflow keeps them the same way between pushes to main, and tags build them again.

[qualify-appimage.sh](update/qualify-appimage.sh) then runs on clean Ubuntu 22.04 (x64 only), Ubuntu 24.04 and current Fedora containers with no mpv, FFmpeg or Qt installed, each in its own job. The workflow lists the packages each needs. It runs the smoke test, then [plays a video](linux/test_desktop.py) on private X11 and Wayland displays to check MPRIS, display sleep and the keyring, and finally runs the updater's [replacement script](update/install-appimage.sh). Fedora mounts the image through FUSE and Ubuntu unpacks it. The oldest Ubuntu for each architecture runs every smoke check. The other systems play for 10 seconds instead, which shows that the libraries, drivers and desktop services work, because the smoke checks bring their own fonts and render the same everywhere. Check the native file dialogs in a desktop session, and hardware decoding on a physical machine. On December 16, 2026, the ARM64 AppImage passed playback, native dialog, display sleep, media control and keyring checks under GNOME 50 in the Ubuntu 26.04 VM. With the DEB removed, it also added itself to the menu, became the default player, followed a moved file and showed waveforms and badges in Files.

For release candidates and stable builds, [prepare-dmg.sh](update/prepare-dmg.sh) creates a drag-to-Applications disk image from the verified Player.app updater ZIP. To package locally, activate a Python 3.11+ virtual environment and run `python3 -m pip install --require-hashes -r update/dmg-requirements.txt` from this directory. Then run `bash update/prepare-dmg.sh successor`.

The script sets up the Finder window on a writable image without launching Finder. It remounts the compressed image read-only and checks the layout, background, Mono volume icon, Applications shortcut, bundle contents, signature and version before writing the checksum. To check a CI artifact, open the DMG on a Mac that hasn't mounted it before. In light and dark mode, check that the arrow points from Player to Applications and both labels are legible. Finder's “Show all filename extensions” setting controls whether you see `.app`.

Check both a separate Finder window and a tab in a larger window. The separate window should be compact with its toolbar, sidebar and status bar hidden. A tab inherits the host window's size and controls. The white edges of the artwork should blend into the extra space.

The local ARM64 rehearsal used disposable copies of `0.1.0-beta.1` and a temporary `0.1.0-beta.2`. Each package passed SHA-256 verification. The upgrade tests used headless version checks for relaunch.

- macOS exchanged the signed bundles and restored beta.1 after a simulated launch failure. The test used ad hoc signatures.
- Ubuntu installed the DEBs under a temporary dpkg root, upgraded to beta.2 and rejected a downgrade through the installer. Explicitly reinstalling the beta.1 DEB restored the original version. The test omitted the interactive PolicyKit prompt.
- Windows upgraded the portable folder under the default Restricted PowerShell policy and kept the previous copy. A simulated launch failure restored beta.1 and the restored executable reported the expected version.

The subsequent [unsigned beta.2 prerelease](https://github.com/406labs/player/releases/tag/qt-v0.1.0-beta.2) exercised the live feed on all three ARM64 platforms. Beta.1 offered it on Beta, skipped it on Stable and verified the downloaded packages. Upgrades used disposable installs and headless version checks. Production signatures, interactive authorization and normal desktop relaunch still need qualification.

The [desktop workflow](../../.github/workflows/release.yml) runs on relevant pull requests, pushes to main, manual dispatch and release tags. Each runner builds, tests and stages a package, runs headless playback and a 90-second stress test, and uploads the package and SHA-256 file for seven days. Pull requests build only Ubuntu and Windows on x64 and skip the stress test. They add the Mac or the AppImages when they change that platform's code or packaging. On Windows they install, upgrade and remove the MSI, and rehearse the portable upgrade, only when they change `qualify.sh`, the Windows update scripts, `rehearse.py` or the updater sources. A separate job [checks filenames and digests](update/verify-release.sh) for macOS ARM64, Linux ARM64 and x64 (DEB and AppImage), and Windows ARM64 and x64. Pull request jobs have read-only access.

For 1.0, each runner [rehearses upgrades and rollback](update/rehearse.py) from disposable copies of beta.4 and RC1. The script verifies each published package against a pinned SHA-256 before running it. Linux runs the installer's validation checks and directs dpkg to a temporary root in place of the privileged install. Mac and Windows run their recovery scripts with a simulated GUI launch failure, verify the restored version, then retry successfully and check cleanup. Interactive authorization and desktop relaunch still need manual testing.

For each release, set [VERSION.txt](VERSION.txt) to its new version and add a section for it to [RELEASES.md](RELEASES.md). Player shows that section under **What’s New**, and the draft GitHub release opens with it. The `release-notes` test and the workflow fail without one. Prereleases need their own section. A final version's section covers everything since the last stable release. A matching tag push (for example `v1.1.0` or `v1.2.0-beta.1`) prepares an unpublished release after verification. For a preview, a manual run with **draft** enabled does the same. A mismatched tag fails the build. The draft also gets `player-languages.tar`, the [language detector](README.md#the-language-detector) that this version downloads. [language-file.sh](update/language-file.sh) copies it from the newest release that has the file with the checksum in `ModelCatalog.cpp`, drafts included, and the workflow stops before it creates the release when there’s none. Review the unsigned assets, installation and rollback before publishing. Beta and RC tags are marked as prereleases. Turn on **Set as latest release** only for a stable release. Publishing a stable release rebuilds the [website](https://406labs.github.io/player/) with its downloads ([site.yml](../../.github/workflows/site.yml)). The release starts a second Website run on `main`, which deploys `site/` as it is in the release's tag and fails if that page isn't live within 12 minutes. If that run fails or didn't start, run the workflow by hand on `main` with the tag as the commit. Merge the release's website changes before the tag, because later ones wait for the next release or a run by hand.

**The first release with the language detector, and every one that changes it,** needs the new file in a draft release before the tag is pushed. For the first one that’s done: the draft “Language files 1” has it. Leave that draft alone until the release is published, check that the release has `player-languages.tar`, then delete the draft. If the draft job stops because it can’t find the file, publish “Language files 1” as a pre-release, rerun the failed job, and turn it back into a draft right after. Its tag doesn’t start with `v`, so no Player offers it as an update. Later releases copy the file from the one before. For a new file, create a draft release of any name, attach the file, and delete the draft afterwards the same way.

For local signing, configure the platform before invoking `qualify.sh`. Leave these variables unset for ordinary preview checks.

- macOS uses `PLAYER_QT_MAC_SIGN_IDENTITY` for a Developer ID Application identity. [Signing](sign-macos.sh) handles nested code before the app and verifies the result. Only ad hoc signing has been exercised. Notarization is separate.
- Windows uses `PLAYER_QT_WINDOWS_CERT_SHA1` and `PLAYER_QT_WINDOWS_TIMESTAMP_URL` with the Windows SDK's signtool on PATH. This signs and verifies the Player executable. Authenticode is untested.
- Ubuntu uses `PLAYER_QT_DEB_SIGN_KEY` to create and verify a detached GPG signature. A disposable key was used only for a local signing test.

Before public distribution, verify clean machines and physical graphics hardware, review dependency licenses and notices, exercise production signing and test installation, updates and rollback on each platform.

## 6. Transition

Beta.3 keeps the shipping Swift updater and default downloads unchanged. Its two-column shortcuts sheet collapses on narrow windows. The headless tests exercise both widths, platform modifiers, and closing with Done. Local qualification passed 11 Mac suites and 10 Ubuntu ARM64 suites. Separate 90-second playback runs completed on both. These short runs do not explain the earlier intermittent pauses.

### Mac upgrade rehearsal

Use an Apple silicon Mac and a fresh output directory.

```sh
bash update/prepare-successor-mac.sh "preview/Player Dev.app" successor
python3 update/rehearse.py successor macOS ARM64 --successor
```

The workflow runs this step for release candidates and final versions. It creates a second Qt ZIP with the name, executable, identifier and media types expected by the Swift updater. Both bundles declare macOS 15.0 as their minimum, and packaging fails when a bundled library needs a newer one. The release check requires both ZIPs for RC and stable and rejects the successor ZIP on beta. A matching `vX.Y.Z` tag prepares an unpublished stable draft after all five builds pass. Check the version against the last published Player, verify signatures and review the extracted apps before publishing manually. No Swift or GTK app is built by this workflow.

The additional Player.app rehearsal starts from the original 0.4.0 and the RC1 replacement bundle. It checks document associations, swaps the two bundles, verifies the new version headlessly and compares the restored executable with its original digest. The original updater skips prereleases.

Local RC1 testing also exercised the Swift installer’s staging checks. Eight Homebrew libraries required macOS 27.2 on a 27.0 host. The local rehearsal used matching libraries from the verified beta.4 package and recomputed the bundle minimum before signing. CI builds packages independently.

The 1.0 headless tests leave interactive authorization, visible desktop relaunch, opening files from the desktop, production signing and physical Windows and Linux graphics hardware for manual verification. Linux users moving from the GTK AppImage need to install the DEB manually. Windows has no legacy Swift app. Keep the original builds available for recovery until the transition is verified.
