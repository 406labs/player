# Player

Player plays local video and audio on **macOS, Windows and Linux**. The same Qt Quick interface and mpv engine power all three versions. Open a file and start watching without scanning a library or setting up a server.

[Downloads](https://github.com/406labs/player/releases) · [Desktop guide and shortcuts](src/desktop/README.md) · [Report a bug](https://github.com/406labs/player/issues/new)

## Install Player 1.0

Choose a 1.0 build from [Releases](https://github.com/406labs/player/releases) and expand **Assets**. The [stable channel](https://github.com/406labs/player/releases/latest) excludes betas and release candidates. Each 1.0 package has a matching `.sha256` file.

| Platform | Intel or AMD (x64) | Arm (ARM64) |
| --- | --- | --- |
| macOS 15+ | — | [Player 1.0.0 DMG](https://github.com/406labs/player/releases/download/v1.0.0/Player-1.0.0-macOS-arm64.dmg) |
| Windows | `Player-Qt-…-Windows-x86_64.zip` | `Player-Qt-…-Windows-arm64.zip` |
| Ubuntu 26.04 | `Player-Qt-…-Linux-x86_64.deb` | `Player-Qt-…-Linux-arm64.deb` |

- **Mac** — Open the DMG, drag **Player** to **Applications**, then eject the disk image. The in-app updater uses the regular Player ZIP. The separate `Player-Qt` ZIP installs **Player Qt.app** alongside the original.
- **Windows** — Extract the entire ZIP to a folder you can write to, then run `player-qt.exe`.
- **Ubuntu** — Run `sudo apt install ./Player-Qt-*.deb` in a folder containing only the matching DEB. For OpenSubtitles credential storage, install `libsecret-tools` and use a desktop with Secret Service.

**Signing** — The 1.0 packages have no publisher signature. Both Mac apps are ad hoc signed and unnotarized. macOS and Windows may show a warning on first launch.

## Upgrading to 1.0

Back up your profile and keep the previous app until you’ve checked your history, playback positions and preferences.

- **Original Mac app** — Choose **Player → Check for Updates** for stable releases. To try a release candidate, install its ZIP manually.
- **Linux AppImage** — Install the DEB manually. Keep the AppImage if you want to switch back.
- **Qt beta or release candidate** — Open **Settings → Updates**. Your Qt profile carries over. Select **Stable** if you only want final releases. Beta.4 users need to install RC1 manually or update directly to the final release.

On a fresh Mac or Linux profile, quit the original app and choose **Import from Player** on first launch. Player copies your data and leaves the original profile intact. See [import and rollback](src/desktop/README.md#first-launch-and-rollback) for existing profiles and recovery.

## Watching a series

- **Resume by folder.** History groups episodes together. Continue where you stopped or open **See Files** to choose another episode, including one you haven’t played yet.
- **Skip intros and outros.** Player checks chapters and compares audio fingerprints across nearby episodes. Press **I** during a marked section to skip it. Automatic skipping is optional.
- **Fix subtitle timing.** Press **⌘S** on macOS or **Ctrl+S** elsewhere. Search for a line, drag it against the audio waveform and export a synced SRT or styled ASS file.
- **Keep a scene.** Bookmark a moment with **B** or mark a range and export a clip with FFmpeg.

The [desktop guide](src/desktop/README.md) also covers Picture in Picture, themes, audio tracks, OpenSubtitles, TVmaze and Finder integration. Local playback needs no account.

<details>
<summary>Earlier versions and screenshots</summary>

The [0.4.0 release](https://github.com/406labs/player/releases/tag/v0.4.0) includes the original Mac DMG and Linux AppImages. The [original guide](docs/guide.md) and these screenshots show the pre-1.0 Mac interface.

![Skip Intro and a timeline preview during playback](docs/screenshots/skip-intro.webp)
![The original subtitle timing sidebar and waveform](docs/screenshots/subtitle-sync.webp)

</details>

## Build from source

Install the [desktop dependencies](src/desktop/README.md#try-it), then run these commands from the repository root.

```sh
cmake -S . -B .build/desktop -DCMAKE_BUILD_TYPE=Release
cmake --build .build/desktop --parallel 3
ctest --test-dir .build/desktop --output-on-failure
```

With a single-configuration generator, run `.build/desktop/src/desktop/player-qt` (`player-qt.exe` on Windows). See [release testing and packaging](src/desktop/BETA.md#5-distribution) for platform-specific checks.

## Credits and license

The original Linux port is by [Piseis](https://github.com/Piseis). Screenshots use the Blender Foundation open movies [Tears of Steel](https://studio.blender.org/films/tears-of-steel/), [Big Buck Bunny](https://studio.blender.org/films/big-buck-bunny/), [Sintel](https://studio.blender.org/films/sintel/) and [Elephants Dream](https://studio.blender.org/films/elephants-dream/) (CC BY 3.0), © Blender Foundation.

[GPL-3.0-or-later](LICENSE). Release builds include mpv, FFmpeg and other libraries under their own licenses.
