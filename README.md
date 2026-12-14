# Player

Player plays local video and audio on macOS, Windows and Linux. The 1.0 release candidate uses Qt Quick and mpv across all three platforms. Open a file and watch it without scanning a library or setting up a server.

![Player paused during an episode's opening, with the Skip Intro button and a timeline preview labeled Intro](docs/screenshots/skip-intro.webp)

## Highlights

- **Skip intros and outros without setup.** Player compares audio fingerprints across nearby episodes to find the opening and ending theme, then shows **Skip Intro** / **Skip Outro** while they play.
- **Fix out-of-sync subtitles in place.** Match a spoken line to the current time, fix drift with a second point, or drag subtitle blocks over the audio waveform. Export the result as SRT or ASS.
- **Pick up where you left off.** Recent files are grouped by folder with progress and **Continue Watching**, and the episode sidebar shows each episode's progress.
- **And more:** bookmarks, Picture in Picture, clip export, OpenSubtitles search, TVmaze posters and episode info, themes, and Finder tags and progress comments.

![Subtitle timing sidebar and the Visual Subtitle Sync waveform drawer open together](docs/screenshots/subtitle-sync.webp)

The [desktop guide](src/desktop/README.md) covers the 1.0 shortcuts, settings and platform integrations. The [original guide](docs/guide.md) and screenshots describe the earlier Mac and Linux apps.

## Trying Player 1.0

The current source builds **1.0.0-rc.1**. You can [build it locally](#build-from-source). Published previews appear under [Releases](https://github.com/406labs/player/releases). Stable installs skip release candidates. Beta.4 users need to install the first RC manually.

- **macOS, Apple silicon** — For side-by-side testing, use the `Player-Qt` ZIP and keep the original Player.app. The separate `Player` ZIP replaces Player.app.
- **Windows, x64 and ARM64** — Extract the entire portable ZIP into a fresh folder.
- **Ubuntu 26.04, x64 and ARM64** — Install the DEB with `sudo apt install ./Player-Qt-*.deb` from a folder containing just the matching package. Keep the old AppImage for rollback.

Back up your profile before testing. On first launch, a fresh Mac or Linux profile can copy existing Player data. See [migration and rollback](src/desktop/README.md#first-launch-and-rollback).

## Current stable downloads

Get the latest release from [Releases](https://github.com/406labs/player/releases/latest).

**macOS:** download the `.dmg` and drag Player to Applications. Builds are for Apple silicon and bundle everything they need. Player isn't notarized, so allow the first launch in **System Settings → Privacy & Security → Open Anyway**, or run `xattr -dr com.apple.quarantine /Applications/Player.app`.

**Linux** (v0.2.0 and later): download `Player-<version>-Linux-x86_64.AppImage`, or `Player-<version>-Linux-aarch64.AppImage` on ARM64 (releases after v0.3.1), run `chmod +x Player-*.AppImage`, and open it. Needs a distribution from 2024 or later, such as Ubuntu 24.04 or Fedora 40.

On macOS, choose **Player → Check for Updates…** to download a newer release. Choose **Install and Restart** when you’re ready to close playback. **About Player** shows the installed version, build, credits and licenses. Older versions without the update menu need one manual upgrade.

## Build from source

Install the [desktop dependencies](src/desktop/README.md#try-it), then run these commands from the repository root.

```sh
cmake -S . -B .build/desktop -DCMAKE_BUILD_TYPE=Release
cmake --build .build/desktop --parallel 3
ctest --test-dir .build/desktop --output-on-failure
```

With a single-configuration generator the executable is `.build/desktop/src/desktop/player-qt` (`player-qt.exe` on Windows). See [Development](docs/development.md) for packaging, tests and the original Swift builds.

## Credits

The Linux port is by [Piseis](https://github.com/Piseis). Screenshots use Blender Foundation open movies: [Tears of Steel](https://studio.blender.org/films/tears-of-steel/), [Big Buck Bunny](https://studio.blender.org/films/big-buck-bunny/), [Sintel](https://studio.blender.org/films/sintel/) (CC BY 3.0) and [Elephants Dream](https://studio.blender.org/films/elephants-dream/) (CC BY 2.5), © Blender Foundation.

## License

[GPL-3.0-or-later](LICENSE). Release builds include mpv, FFmpeg and other libraries under their own licenses.
